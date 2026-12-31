"""Verify real PIT startup timeout and permanent resource retention in QEMU."""
import argparse
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/ap-startup/timeout'


def run_case(qemu, mode, cpus):
    label = f'{mode}-{cpus}cpu-timeout-bios'
    serial = WORK / (label + '.log')
    stderr = WORK / (label + '.stderr.log')
    image = WORK / (mode + '.iso')
    assert image.is_file(), image
    serial.write_bytes(b'')
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-accel', 'tcg',
               '-m', '512', '-smp', str(cpus), '-cdrom', str(image),
               '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-nic', 'none', '-serial', 'file:' + str(serial),
               '-no-reboot', '-no-shutdown']
    if mode == 'headless':
        command += ['-vga', 'none']
    common = ['[CPU-TOPOLOGY] MADT READY',
              '[CPU-TOPOLOGY] ENABLED CPUS=' + str(cpus) + '\n',
              '[CPU-TOPOLOGY] RUNNING CPUS=1\n',
              '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
              '[IRQ] APIC BACKEND ACTIVE', '[IRQ] APIC PIT DELIVERY PASS',
              '[CPU-STARTUP] STARTED CPUS=1\n',
              '[CPU-STARTUP] PARKED APS=0\n',
              '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
              '[RUNTIME] READY ' + mode.upper(),
              '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    sequence = ['[AP-EXECUTE] STARTUP RESOURCES PUBLISHED',
                '[AP-EXECUTE] INIT SENT',
                '[AP-TIMEOUT] SIPI WITHHELD BY FIXTURE',
                '[AP-EXECUTE] FAILURE RESULT=5 STAGE=00000001',
                '[AP-EXECUTE] STARTUP FAILED; RESOURCES RETAINED',
                '[AP-TIMEOUT] REAL PIT DEADLINE AND RESOURCE RETENTION PASS',
                '[AP-EXECUTE] FAILED; BSP RETAINED']
    denied = '[AP-EXECUTE] DENIED; BSP RETAINED'
    inject = cpus > 1
    required = common + (sequence + [
        '[AP-PREPARE] TRAMPOLINE CONTEXT PASS; UNARMED; RESOURCES RECLAIMED',
        '[CPU-STARTUP] UNCERTAIN APS=1\n'] if inject else [
        denied, '[AP-PREPARE] DENIED; NO AP STARTED', '[CPU-STARTUP] UNCERTAIN APS=0\n'])
    forbidden = ['[AP-EXECUTE] SIPI SENT', '[AP-EXECUTE] ONE AP PARKED',
                 '[AP-EXECUTE] PRIVATE DESCRIPTORS VERIFIED',
                 '[AP-EXECUTE] PUBLICATION FAILED', '[AP-EXECUTE] CPU STATE',
                 '[AP-TIMEOUT] TEST FAILED', '[AP-PREPARE] FAILED',
                 '[AP-BOOT-CLAIM] FAILED', 'SELF TEST FAILED',
                 '[CPU] EXCEPTION FAILED', '[RUNTIME-PROBE] FAIL',
                 '[IRQ] APIC ROLLBACK FAILED']
    forbidden += [denied] if inject else sequence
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
                    if inject:
                        assert all(text.count(marker) == 1 for marker in sequence)
                        positions = [text.index(marker) for marker in sequence]
                        assert positions == sorted(positions), positions
                        assert text.index('[IRQ] APIC PIT DELIVERY PASS') < positions[0]
                        assert positions[-1] < text.index('[RUNTIME] READY ' + mode.upper())
                    else:
                        assert text.count(denied) == 1
                    entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
                    states = re.findall(r'\[CPU-STARTUP\] LOGICAL ID=(\d+) APIC ID=(\d+) (STARTUP UNCERTAIN|STARTUP PENDING|DISCOVERED|PARKED)', text)
                    assert len(entries) == cpus and len(states) == cpus - 1
                    for index, item in enumerate(states, start=1):
                        assert item[:2] == entries[index][:2]
                        expected = 'STARTUP UNCERTAIN' if inject and index == 1 else 'DISCOVERED'
                        assert item[2] == expected, (item, expected)
                    time.sleep(2)
                    text = serial.read_text(errors='replace')
                    assert process.poll() is None
                    assert not any(marker in text for marker in forbidden)
                    assert re.findall(r'\[CPU-TOPOLOGY\] RUNNING CPUS=(\d+)', text) == ['1']
                    if inject:
                        assert all(text.count(marker) == 1 for marker in sequence)
                    print('[PASS]', label, 'Real PIT timeout; published resources retained; BSP runtime healthy' if inject else 'Single CPU startup denied', flush=True)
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
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    count = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus)
            count += 1
    print(f'[PASS] AP timeout acceptance {count}/{len(modes) * len(args.cpus)}', flush=True)


if __name__ == '__main__':
    main()
