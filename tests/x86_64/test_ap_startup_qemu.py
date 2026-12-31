"""Verify isolated BIOS AP startup prerequisites without starting APs."""
import argparse
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/ap-startup'


def run_case(qemu, mode, cpus, execute=False):
    work = WORK / 'execute' if execute else WORK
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
    expected = '[AP-STARTUP-FIXTURE] PREREQUISITES READY; NO AP STARTED' if cpus > 1 else '[AP-STARTUP-FIXTURE] PREREQUISITES UNAVAILABLE; BSP RETAINED'
    expected_delivery = '[AP-BOOT-PAGE] LOADER PAYLOAD VERIFIED; READ ONLY' if cpus > 1 else '[AP-BOOT-PAGE] UNAVAILABLE; NO WRITE AUTHORIZED'
    expected_claim = '[AP-BOOT-CLAIM] WRITE RESTORE PASS; UNPUBLISHED' if cpus > 1 else '[AP-BOOT-CLAIM] DENIED; NO WRITE AUTHORIZED'
    expected_preparation = '[AP-PREPARE] TRAMPOLINE CONTEXT PASS; UNARMED; RESOURCES RECLAIMED' if cpus > 1 else '[AP-PREPARE] DENIED; NO AP STARTED'
    expect_execution = execute and cpus > 1
    execution_markers = [
        '[AP-EXECUTE] INIT SENT',
        '[AP-EXECUTE] SIPI SENT',
        '[AP-EXECUTE] PRIVATE DESCRIPTORS VERIFIED; AP PARKED',
        '[AP-EXECUTE] ONE AP PARKED; BSP SCHEDULER RETAINED'
    ]
    execution_denied = '[AP-EXECUTE] DENIED; BSP RETAINED'
    required = [expected, expected_delivery, expected_claim, expected_preparation,
                *(execution_markers if expect_execution else [execution_denied]),
                '[CPU-STARTUP] STARTED CPUS=' + ('2' if expect_execution else '1') + '\n',
                '[CPU-STARTUP] PARKED APS=' + ('1' if expect_execution else '0') + '\n',
                '[CPU-STARTUP] UNCERTAIN APS=0\n',
                '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
                '[CPU-TOPOLOGY] MADT READY',
                '[CPU-TOPOLOGY] ENABLED CPUS=' + str(cpus) + '\n',
                '[CPU-TOPOLOGY] RUNNING CPUS=1\n',
                '[CPU-RUNTIME] REGISTERED CPUS=' + str(cpus) + '\n',
                '[CPU-RUNTIME] BSP GDT TSS IST ACTIVE PASS',
                '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
                '[AP-BOOT-MEMORY] CANDIDATE FOUND; NO WRITE AUTHORIZED',
                '[APIC-PROBE] CONTROLLER DISCOVERY READY',
                '[IRQ] APIC BACKEND ACTIVE',
                '[IRQ] APIC PIT DELIVERY PASS',
                '[RUNTIME] READY ' + mode.upper(),
                '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    forbidden = [*([execution_denied] if expect_execution else execution_markers),
                 '[AP-EXECUTE] FAILED',
                 '[AP-EXECUTE] STARTUP FAILED', '[AP-PREPARE] FAILED', '[AP-BOOT-CLAIM] FAILED', 'SELF TEST FAILED', '[CPU] EXCEPTION FAILED',
                 '[IRQ] APIC ROLLBACK FAILED', '[RUNTIME-PROBE] FAIL',
                 '[AP-STARTUP-FIXTURE] INIT SENT', '[AP-STARTUP-FIXTURE] SIPI SENT']
    if mode == 'headless':
        forbidden.append('[FB] READY')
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
                    entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
                    assert len(entries) == cpus, entries
                    assert [int(item[0]) for item in entries] == list(range(cpus)), entries
                    assert len({int(item[1]) for item in entries}) == cpus, entries
                    assert entries[0][2] == 'BSP ONLINE', entries
                    assert all(item[2] == 'AP DISCOVERED' for item in entries[1:]), entries
                    assert text.count(expected) == 1
                    assert text.count(expected_delivery) == 1
                    assert text.count('[AP-BOOT-PAGE]') == 1
                    assert text.count(expected_claim) == 1
                    assert text.count('[AP-BOOT-CLAIM]') == 1
                    assert text.count(expected_preparation) == 1
                    assert text.count('[AP-PREPARE]') == 1
                    if expect_execution:
                        assert all(text.count(marker) == 1 for marker in execution_markers)
                        positions = [text.index(marker) for marker in execution_markers]
                        assert positions == sorted(positions), positions
                        assert text.index('[IRQ] APIC PIT DELIVERY PASS') < positions[0]
                        assert positions[-1] < text.index('[RUNTIME] READY ' + mode.upper())
                    else:
                        assert text.count(execution_denied) == 1
                    startup_entries = re.findall(r'\[CPU-STARTUP\] LOGICAL ID=(\d+) APIC ID=(\d+) (PARKED|DISCOVERED|STARTUP PENDING|STARTUP UNCERTAIN)', text)
                    assert len(startup_entries) == cpus - 1, startup_entries
                    for index, item in enumerate(startup_entries, start=1):
                        assert item[:2] == entries[index][:2], item
                        expected_state = 'PARKED' if expect_execution and index == 1 else 'DISCOVERED'
                        assert item[2] == expected_state, (item, expected_state)
                    time.sleep(1)
                    text = serial.read_text(errors='replace')
                    assert process.poll() is None
                    assert not any(marker in text for marker in forbidden)
                    assert re.findall(r'\[CPU-TOPOLOGY\] RUNNING CPUS=(\d+)', text) == ['1']
                    print('[PASS]', label, 'One AP parked; BSP scheduler retained' if expect_execution else 'AP execution denied; BSP only', expected_delivery, expected_claim, expected_preparation, flush=True)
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
    parser.add_argument('--execute', action='store_true', help='Test the isolated one-AP execution images instead of preparation-only images')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--cpus', type=int, nargs='+', choices=(1, 2, 4, 8), default=[1, 2, 4, 8])
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    count = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus, args.execute)
            count += 1
    phase = 'one-AP execution' if args.execute else 'prerequisite'
    print(f'[PASS] AP startup {phase} acceptance {count}/{len(modes) * len(args.cpus)}', flush=True)


if __name__ == '__main__':
    main()
