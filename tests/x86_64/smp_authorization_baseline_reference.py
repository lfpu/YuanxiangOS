"""Isolated BIOS QEMU SMP synchronization acceptance.

The initial authorization-only baseline must not launch any AP.
Later execution stages require additional explicit runtime evidence.
"""
import argparse
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/smp-sync'


def run_case(qemu, mode, cpus):
    label = '%s-%dcpu-bios' % (mode, cpus)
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
    authorized = '[SMP-SYNC-FIXTURE] AUTHORIZED; EXECUTION NOT ENABLED'
    runtime = '[RUNTIME] READY ' + mode.upper()
    required = [authorized,
                '[CPU-TOPOLOGY] MADT READY',
                '[CPU-TOPOLOGY] ENABLED CPUS=%d\n' % cpus,
                '[CPU-TOPOLOGY] RUNNING CPUS=1\n',
                '[CPU-RUNTIME] REGISTERED CPUS=%d\n' % cpus,
                '[CPU-RUNTIME] BSP GDT TSS IST ACTIVE PASS',
                '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
                '[AP-MULTI-PREPARE] DENIED OR FAILED; NO AP STARTED',
                '[AP-MULTI-MEMORY] DENIED; NO WRITE AUTHORIZED',
                '[AP-MULTI-CONTEXT] DENIED; NO CONTEXT PREPARED',
                '[AP-MULTI-EXECUTE] DENIED; BSP RETAINED',
                '[CPU-STARTUP] STARTED CPUS=1\n',
                '[CPU-STARTUP] PARKED APS=0\n',
                '[CPU-STARTUP] UNCERTAIN APS=0\n',
                '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
                '[IRQ] APIC BACKEND ACTIVE',
                '[IRQ] APIC PIT DELIVERY PASS',
                runtime,
                '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    forbidden = ['[SMP-SYNC-FIXTURE] DENIED',
                 '[AP-MULTI-EXECUTE] STARTUP RESOURCES PUBLISHED',
                 '[AP-MULTI-PREPARE] SLOT=',
                 '[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS',
                 '[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED',
                 '[AP-MULTI-EXECUTE] SLOT=',
                 '[AP-MULTI-TIMEOUT]', '[AP-TIMEOUT]',
                 'INIT SENT', 'SIPI SENT',
                 '[CPU] EXCEPTION FAILED', 'SELF TEST FAILED',
                 '[IRQ] APIC ROLLBACK FAILED', '[RUNTIME-PROBE] FAIL']
    if mode == 'headless':
        forbidden.append('[FB] READY')

    def verify(text):
        assert all(marker in text for marker in required), serial
        assert not any(marker in text for marker in forbidden), serial
        assert text.count(authorized) == 1, serial
        assert text.index(authorized) < text.index(runtime), serial
        entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
        assert len(entries) == cpus, entries
        assert [int(item[0]) for item in entries] == list(range(cpus)), entries
        assert len({int(item[1]) for item in entries}) == cpus, entries
        assert entries[0][2] == 'BSP ONLINE', entries
        assert all(item[2] == 'AP DISCOVERED' for item in entries[1:]), entries
        startup = re.findall(r'\[CPU-STARTUP\] LOGICAL ID=(\d+) APIC ID=(\d+) (PARKED|DISCOVERED|STARTUP PENDING|STARTUP UNCERTAIN)', text)
        assert startup == [(item[0], item[1], 'DISCOVERED') for item in entries[1:]], startup
        for field, expected in (('STARTED CPUS', 1), ('PARKED APS', 0),
                                ('UNCERTAIN APS', 0), ('SCHEDULABLE CPUS', 1)):
            values = re.findall(r'\[CPU-STARTUP\] ' + field + r'=(\d+)', text)
            assert values == [str(expected)], (field, values, serial)

    with stderr.open('wb') as errors:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=errors)
        try:
            deadline = time.monotonic() + 60
            text = ''
            while time.monotonic() < deadline:
                assert process.poll() is None, (label, process.returncode, stderr)
                text = serial.read_text(errors='replace')
                assert not any(marker in text for marker in forbidden), serial
                if all(marker in text for marker in required):
                    verify(text)
                    time.sleep(1)
                    assert process.poll() is None, serial
                    verify(serial.read_text(errors='replace'))
                    print('[PASS]', label, 'SMP authorized; AP execution disabled; BSP runtime healthy', flush=True)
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
    passed = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus)
            passed += 1
    print('[PASS] SMP authorization-only QEMU acceptance %d/%d' % (passed, len(modes) * len(args.cpus)), flush=True)


if __name__ == '__main__':
    main()
