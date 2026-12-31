"""Verify actual BIOS GRUB delivery of seven independent AP startup pages.

This acceptance stage must not publish startup resources or send INIT/SIPI.
All discovered APs must remain offline; only the BSP is schedulable.
"""
import argparse
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/ap-startup/multi-prepare'


def run_case(qemu, mode, cpus, memory_test=False, context_test=False, execute_test=False):
    work = WORK.parent / 'multi-execute' if execute_test else WORK.parent / 'multi-context' if context_test else WORK.parent / 'multi-memory' if memory_test else WORK
    context_test = context_test or execute_test
    memory_test = memory_test or context_test
    parked = cpus - 1 if execute_test else 0
    label = f'{mode}-{cpus}cpu-bios'
    serial = work / (label + '.log')
    stderr = work / (label + '.stderr.log')
    serial.write_bytes(b'')
    image = work / (mode + '.iso')
    assert image.is_file(), image
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-accel', 'tcg',
               '-m', '512', '-smp', str(cpus), '-cdrom', str(image),
               '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-nic', 'none', '-serial', 'file:' + str(serial),
               '-no-reboot', '-no-shutdown']
    if mode == 'headless':
        command += ['-vga', 'none']
    slots = [f'[AP-MULTI-PREPARE] SLOT={index} LOADER PAGE VERIFIED' for index in range(1, 8)]
    ready = '[AP-MULTI-PREPARE] ALL SEVEN LOADER PAGES VERIFIED; READ ONLY'
    required = slots + [ready,
        '[AP-BOOT-PAGE] UNAVAILABLE; NO WRITE AUTHORIZED',
        '[AP-BOOT-CLAIM] DENIED; NO WRITE AUTHORIZED',
        '[AP-PREPARE] DENIED; NO AP STARTED',
        '[AP-STARTUP-FIXTURE] PREREQUISITES UNAVAILABLE; BSP RETAINED',
        '[CPU-TOPOLOGY] MADT READY',
        f'[CPU-TOPOLOGY] ENABLED CPUS={cpus}\n',
        '[CPU-TOPOLOGY] RUNNING CPUS=1\n',
        f'[CPU-RUNTIME] REGISTERED CPUS={cpus}\n',
        '[CPU-RUNTIME] BSP GDT TSS IST ACTIVE PASS',
        '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
        f'[CPU-STARTUP] STARTED CPUS={parked + 1}\n',
        f'[CPU-STARTUP] PARKED APS={parked}\n',
        '[CPU-STARTUP] UNCERTAIN APS=0\n',
        '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
        '[IRQ] APIC BACKEND ACTIVE',
        '[IRQ] APIC PIT DELIVERY PASS',
        '[RUNTIME] READY ' + mode.upper(),
        '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    forbidden = ['[AP-MULTI-PREPARE] DENIED OR FAILED',
                 '[AP-BOOT-CLAIM] WRITE RESTORE PASS',
                 '[AP-PREPARE] TRAMPOLINE CONTEXT PASS',
                 'INIT SENT', 'SIPI SENT', '[AP-TIMEOUT]',
                 '[AP-EXECUTE] PRIVATE DESCRIPTORS VERIFIED',
                 '[AP-EXECUTE] ONE AP PARKED', '[AP-EXECUTE] FAILED',
                 '[AP-EXECUTE] STARTUP FAILED',
                 '[AP-BOOT-CLAIM] FAILED', '[AP-PREPARE] FAILED',
                 'SELF TEST FAILED', '[CPU] EXCEPTION FAILED',
                 '[IRQ] APIC ROLLBACK FAILED', '[RUNTIME-PROBE] FAIL']
    memory_pass = '[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS; ALL CLAIMS RELEASED; UNPUBLISHED'
    memory_single = '[AP-MULTI-MEMORY] NO AUXILIARY CPU; NO WRITE AUTHORIZED'
    memory_denied = '[AP-MULTI-MEMORY] DENIED; NO WRITE AUTHORIZED'
    memory_expected = memory_pass if memory_test and cpus > 1 else memory_single if memory_test else memory_denied
    required.append(memory_expected)
    context_pass = '[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED; UNARMED; RESOURCES RECLAIMED'
    context_single = '[AP-MULTI-CONTEXT] NO AUXILIARY CPU; NO CONTEXT PREPARED'
    context_denied = '[AP-MULTI-CONTEXT] DENIED; NO CONTEXT PREPARED'
    context_expected = context_pass if context_test and cpus > 1 else context_single if context_test else context_denied
    required.append(context_expected)
    forbidden.extend(marker for marker in (context_pass, context_single, context_denied) if marker != context_expected)
    forbidden.append('[AP-MULTI-CONTEXT] FAILED')
    forbidden.extend(marker for marker in (memory_pass, memory_single, memory_denied) if marker != memory_expected)
    forbidden.append('[AP-MULTI-MEMORY] FAILED')
    forbidden.append('[AP-MULTI-TIMEOUT]')
    execution_pass = '[AP-MULTI-EXECUTE] ALL TARGET APS PARKED; BSP SCHEDULER RETAINED'
    execution_single = '[AP-MULTI-EXECUTE] NO AUXILIARY CPU; BSP RETAINED'
    execution_denied = '[AP-MULTI-EXECUTE] DENIED; BSP RETAINED'
    execution_expected = execution_pass if parked else execution_single if execute_test else execution_denied
    required.append(execution_expected)
    forbidden.extend(marker for marker in (execution_pass, execution_single, execution_denied) if marker != execution_expected)
    forbidden.extend(['[AP-MULTI-EXECUTE] FAILED', '[AP-MULTI-EXECUTE] RESOURCE PREPARATION FAILED',
                      '[AP-MULTI-EXECUTE] PUBLICATION FAILED', '[AP-MULTI-EXECUTE] STARTUP UNCERTAIN',
                      '[AP-MULTI-EXECUTE] STATE RECORD FAILED'])
    publication = '[AP-MULTI-EXECUTE] STARTUP RESOURCES PUBLISHED'
    retention = '[AP-MULTI-EXECUTE] ALL PRIVATE RESOURCES RETAINED; SCHEDULABLE BSP ONLY'
    init_sent = '[AP-MULTI-EXECUTE] INIT SENT'
    sipi_sent = '[AP-MULTI-EXECUTE] SIPI SENT'
    parked_markers = [f'[AP-MULTI-EXECUTE] SLOT={id} PRIVATE DESCRIPTORS ACTIVE; AP PARKED' for id in range(1, parked + 1)]
    if parked:
        forbidden.remove('INIT SENT')
        forbidden.remove('SIPI SENT')
        forbidden.extend(['[AP-EXECUTE] INIT SENT', '[AP-EXECUTE] SIPI SENT',
                          '[AP-STARTUP-FIXTURE] INIT SENT', '[AP-STARTUP-FIXTURE] SIPI SENT'])
        required.extend([publication, retention, init_sent, sipi_sent, *parked_markers])
    else:
        forbidden.extend([publication, retention, '[AP-MULTI-EXECUTE] SLOT='])
    if mode == 'headless':
        forbidden.append('[FB] READY')

    def verify(text):
        assert not any(marker in text for marker in forbidden), (label, serial)
        assert all(text.count(marker) == 1 for marker in slots + [ready, memory_expected, context_expected]), serial
        assert text.count('[AP-MULTI-CONTEXT]') == 1, serial
        assert text.index(memory_expected) < text.index(context_expected), serial
        assert text.index(context_expected) < text.index('[RUNTIME] READY ' + mode.upper()), serial
        assert text.count('[AP-MULTI-MEMORY]') == 1, serial
        assert text.index(ready) < text.index(memory_expected), serial
        assert text.index(memory_expected) < text.index('[RUNTIME] READY ' + mode.upper()), serial
        positions = [text.index(marker) for marker in slots + [ready]]
        assert positions == sorted(positions), serial
        entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
        assert len(entries) == cpus, entries
        assert [int(item[0]) for item in entries] == list(range(cpus)), entries
        assert len({int(item[1]) for item in entries}) == cpus, entries
        assert entries[0][2] == 'BSP ONLINE', entries
        assert all(item[2] == 'AP DISCOVERED' for item in entries[1:]), entries
        startup = re.findall(r'\[CPU-STARTUP\] LOGICAL ID=(\d+) APIC ID=(\d+) (PARKED|DISCOVERED|STARTUP PENDING|STARTUP UNCERTAIN)', text)
        expected_state = 'PARKED' if execute_test else 'DISCOVERED'
        assert startup == [(item[0], item[1], expected_state) for item in entries[1:]], startup
        assert text.count(execution_expected) == 1, serial
        assert text.count(init_sent) == parked, serial
        assert text.count(sipi_sent) == parked, serial
        assert text.count('[AP-MULTI-EXECUTE] SLOT=') == parked, serial
        assert text.index(context_expected) < text.index(execution_expected), serial
        assert text.index(execution_expected) < text.index('[RUNTIME] READY ' + mode.upper()), serial
        if parked:
            assert text.count(publication) == 1 and text.count(retention) == 1, serial
            cursor = text.index(publication)
            assert text.index('[IRQ] APIC PIT DELIVERY PASS') < cursor, serial
            for marker in parked_markers:
                assert text.count(marker) == 1, serial
                cursor = text.index(init_sent, cursor + 1)
                cursor = text.index(sipi_sent, cursor + 1)
                cursor = text.index(marker, cursor + 1)
            assert cursor < text.index(retention) < text.index(execution_expected), serial
        for field, value in (('STARTED CPUS', parked + 1), ('PARKED APS', parked), ('UNCERTAIN APS', 0), ('SCHEDULABLE CPUS', 1)):
            assert re.findall(r'\[CPU-STARTUP\] ' + field + r'=(\d+)', text) == [str(value)], serial

    with stderr.open('wb') as errors:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=errors)
        try:
            deadline = time.monotonic() + 60
            text = ''
            while time.monotonic() < deadline:
                assert process.poll() is None, (label, process.returncode, stderr)
                text = serial.read_text(errors='replace')
                assert not any(marker in text for marker in forbidden), (label, serial)
                if all(marker in text for marker in required):
                    verify(text)
                    time.sleep(1)
                    assert process.poll() is None, serial
                    verify(serial.read_text(errors='replace'))
                    print('[PASS]', label, memory_expected, ';', context_expected, ';', execution_expected,
                          f'; STARTED={parked + 1} PARKED={parked} UNCERTAIN=0 SCHEDULABLE=1', flush=True)
                    return
                time.sleep(0.1)
            raise RuntimeError((label, [marker for marker in required if marker not in text], serial))
        finally:
            if process.poll() is None:
                process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    stages = parser.add_mutually_exclusive_group()
    stages.add_argument('--memory', action='store_true', help='Verify explicitly authorized independent page write and restore acceptance')
    stages.add_argument('--context', action='store_true', help='Verify independent unarmed AP contexts and complete resource reclamation')
    stages.add_argument('--execute', action='store_true', help='Verify actual sequential AP startup, private descriptors and permanent resource retention')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--cpus', type=int, nargs='+', choices=(1, 2, 4, 8), default=[1, 2, 4, 8])
    args = parser.parse_args()
    assert Path(args.qemu).is_file(), args.qemu
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    count = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus, args.memory, args.context, args.execute)
            count += 1
    phase = 'sequential AP execution and parking' if args.execute else 'independent unarmed context' if args.context else 'memory write and restore' if args.memory else 'read-only loader'
    print(f'[PASS] Multi-AP {phase} acceptance {count}/{len(modes) * len(args.cpus)}', flush=True)


if __name__ == '__main__':
    main()
