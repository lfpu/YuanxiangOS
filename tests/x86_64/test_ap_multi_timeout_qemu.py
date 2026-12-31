"""Verify intermediate multi-AP startup timeout and permanent resource retention."""
import argparse
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/ap-startup/multi-timeout'


def run_case(qemu, mode, cpus):
    label = f'{mode}-{cpus}cpu-bios'
    serial = WORK / (label + '.log')
    stderr = WORK / (label + '.stderr.log')
    image = WORK / (mode + '.iso')
    assert image.is_file(), image
    serial.write_bytes(b'')
    target = min(2, cpus - 1)
    parked = max(0, target - 1)
    uncertain = int(target != 0)
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-accel', 'tcg',
               '-m', '512', '-smp', str(cpus), '-cdrom', str(image),
               '-boot', 'd', '-display', 'none', '-monitor', 'none', '-nic', 'none',
               '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown']
    if mode == 'headless':
        command += ['-vga', 'none']
    publication = '[AP-MULTI-EXECUTE] STARTUP RESOURCES PUBLISHED'
    init = '[AP-MULTI-EXECUTE] INIT SENT'
    sipi = '[AP-MULTI-EXECUTE] SIPI SENT'
    withheld = '[AP-MULTI-TIMEOUT] SIPI WITHHELD BY FIXTURE'
    failure = '[AP-MULTI-EXECUTE] STARTUP UNCERTAIN; RESOURCES RETAINED'
    deadline_pass = '[AP-MULTI-TIMEOUT] REAL PIT DEADLINE PASS; ALL PUBLISHED RESOURCES RETAINED'
    isolation_pass = '[AP-MULTI-TIMEOUT] PREVIOUS APS PARKED; LATER APS UNARMED; BSP SCHEDULER RETAINED'
    timeout_pass = '[AP-MULTI-TIMEOUT] EXPECTED STARTUP FAILURE VERIFIED; BSP RETAINED'
    single = '[AP-MULTI-EXECUTE] NO AUXILIARY CPU; BSP RETAINED'
    slot_markers = [f'[AP-MULTI-EXECUTE] SLOT={id} PRIVATE DESCRIPTORS ACTIVE; AP PARKED' for id in range(1, parked + 1)]
    required = [f'[AP-MULTI-PREPARE] SLOT={id} LOADER PAGE VERIFIED' for id in range(1, 8)]
    required += ['[AP-MULTI-PREPARE] ALL SEVEN LOADER PAGES VERIFIED; READ ONLY',
                 '[IRQ] APIC BACKEND ACTIVE', '[IRQ] APIC PIT DELIVERY PASS',
                 '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
                 f'[CPU-RUNTIME] REGISTERED CPUS={cpus}\n',
                 '[CPU-TOPOLOGY] RUNNING CPUS=1\n',
                 f'[CPU-STARTUP] STARTED CPUS={parked + 1}\n',
                 f'[CPU-STARTUP] PARKED APS={parked}\n',
                 f'[CPU-STARTUP] UNCERTAIN APS={uncertain}\n',
                 '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
                 '[RUNTIME] READY ' + mode.upper(),
                 '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    forbidden = ['[AP-MULTI-EXECUTE] ALL TARGET APS PARKED',
                 '[AP-MULTI-EXECUTE] FAILED', '[AP-MULTI-EXECUTE] STATE RECORD FAILED',
                 '[AP-MULTI-EXECUTE] PUBLICATION FAILED', '[AP-MULTI-EXECUTE] RESOURCE PREPARATION FAILED',
                 '[AP-MULTI-EXECUTE] ALL PRIVATE RESOURCES RETAINED; SCHEDULABLE BSP ONLY',
                 '[AP-MULTI-EXECUTE] DENIED', '[AP-MULTI-MEMORY] FAILED', '[AP-MULTI-CONTEXT] FAILED',
                 '[AP-EXECUTE] INIT SENT', '[AP-EXECUTE] SIPI SENT', '[AP-TIMEOUT]',
                 'SELF TEST FAILED', '[CPU] EXCEPTION FAILED', '[RUNTIME-PROBE] FAIL']
    if target:
        required += ['[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS; ALL CLAIMS RELEASED; UNPUBLISHED',
                     '[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED; UNARMED; RESOURCES RECLAIMED',
                     publication, init, withheld, failure, deadline_pass, isolation_pass, timeout_pass, *slot_markers]
        if parked:
            required.append(sipi)
        forbidden.append(single)
    else:
        required += [single, '[AP-MULTI-MEMORY] NO AUXILIARY CPU; NO WRITE AUTHORIZED',
                     '[AP-MULTI-CONTEXT] NO AUXILIARY CPU; NO CONTEXT PREPARED']
        forbidden += [publication, init, sipi, '[AP-MULTI-TIMEOUT]', '[AP-MULTI-EXECUTE] SLOT=', failure]
    if mode == 'headless':
        forbidden.append('[FB] READY')

    def verify(text):
        assert not any(marker in text for marker in forbidden), serial
        assert all(marker in text for marker in required), serial
        assert text.count(init) == target, serial
        assert text.count(sipi) == parked, serial
        assert text.count('[AP-MULTI-EXECUTE] SLOT=') == parked, serial
        entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
        assert len(entries) == cpus, entries
        assert [int(item[0]) for item in entries] == list(range(cpus)), entries
        assert len({item[1] for item in entries}) == cpus, entries
        assert entries[0][2] == 'BSP ONLINE', entries
        assert all(item[2] == 'AP DISCOVERED' for item in entries[1:]), entries
        states = re.findall(r'\[CPU-STARTUP\] LOGICAL ID=(\d+) APIC ID=(\d+) (PARKED|DISCOVERED|STARTUP PENDING|STARTUP UNCERTAIN)', text)
        expected = [(item[0], item[1], 'PARKED' if id < target else 'STARTUP UNCERTAIN' if id == target else 'DISCOVERED') for id, item in enumerate(entries[1:], 1)]
        assert states == expected, (states, expected)
        for field, value in [('STARTED CPUS', parked + 1), ('PARKED APS', parked), ('UNCERTAIN APS', uncertain), ('SCHEDULABLE CPUS', 1)]:
            assert re.findall(r'\[CPU-STARTUP\] ' + field + r'=(\d+)', text) == [str(value)], serial
        if target:
            for marker in [publication, withheld, failure, deadline_pass, isolation_pass, timeout_pass, *slot_markers]:
                assert text.count(marker) == 1, (marker, serial)
            cursor = text.index(publication)
            assert text.index('[IRQ] APIC PIT DELIVERY PASS') < cursor
            for marker in slot_markers:
                for event in [init, sipi, marker]:
                    cursor = text.index(event, cursor + 1)
            for event in [init, withheld, failure, deadline_pass, isolation_pass, timeout_pass]:
                cursor = text.index(event, cursor + 1)
            assert cursor < text.index('[CPU-STARTUP] STARTED CPUS=') < text.index('[RUNTIME] READY ' + mode.upper())
        else:
            assert text.count(single) == 1

    with stderr.open('wb') as errors:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=errors)
        try:
            deadline = time.monotonic() + 60
            while time.monotonic() < deadline:
                assert process.poll() is None, (label, process.returncode, stderr)
                text = serial.read_text(errors='replace')
                assert not any(marker in text for marker in forbidden), (label, serial)
                if all(marker in text for marker in required):
                    verify(text)
                    time.sleep(2)
                    assert process.poll() is None, serial
                    verify(serial.read_text(errors='replace'))
                    print(f'[PASS] {label} TARGET={target} STARTED={parked + 1} PARKED={parked} UNCERTAIN={uncertain} SCHEDULABLE=1; ' + ('real PIT timeout and published resource retention verified' if target else 'no AP startup authorized'), flush=True)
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
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--cpus', type=int, nargs='+', choices=(1, 2, 4, 8), default=[1, 2, 4, 8])
    args = parser.parse_args()
    assert Path(args.qemu).is_file(), args.qemu
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    count = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus)
            count += 1
    print(f'[PASS] Multi-AP timeout acceptance {count}/{len(modes) * len(args.cpus)}', flush=True)


if __name__ == '__main__':
    main()
