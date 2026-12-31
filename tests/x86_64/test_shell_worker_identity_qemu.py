"""Boot the modified ShellWorker fixture and require actual launch rejection."""
import argparse
import shutil
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/shell-worker-negative'


def run_case(qemu, firmware):
    name = 'uefi' if firmware else 'bios'
    serial = WORK / (name + '.log')
    stderr = WORK / (name + '.stderr.log')
    if serial.exists():
        serial.unlink()
    command = [qemu, '-m', '512', '-smp', '1', '-accel', 'tcg',
               '-cdrom', str(WORK / 'headless.iso'), '-boot', 'd',
               '-display', 'none', '-monitor', 'none', '-nic', 'none',
               '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown']
    if firmware:
        variables = WORK / 'uefi-vars.fd'
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                    '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)]
    required = ['[TTY] UNTRUSTED SHELL WORKER LAUNCH REJECTED PASS',
                '[TTY] RING3 ABI AND LIFECYCLE PASS',
                '[TTY] BLOCKING READINESS AND TIMEOUT PASS', '[TTY] BLOCKED TERMINATION AND WAIT GENERATION REUSE PASS', '[GUIIPC] RING3 EVENT WAIT AND GENERATION RECLAIM PASS', '[TIMER-WAIT] RING3 DEADLINE CANCELLATION AND RECLAIM PASS',
                '[USERELF] FILE EXECUTION PASS',
                '[INIT] SERVICE REGISTRY SEALED', '[RUNTIME] READY HEADLESS']
    forbidden = ['[TTY] SHELL WORKER IDENTITY SELF TEST PASS',
                     '[WORKER] RING3 WAIT COMPLETION CANCELLATION AND RECLAIM PASS',
                     '[WORKER] WAIT LIFECYCLE TEST FAILED',
                 '[TTY] SHELL WORKER IDENTITY SELF TEST FAILED',
                 '[TTY] INTEGRATION TEST FAILED', '[CPU] EXCEPTION FAILED']
    with stderr.open('wb') as errors:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=errors)
        try:
            deadline = time.monotonic() + 60
            while time.monotonic() < deadline:
                assert process.poll() is None, (name, process.returncode, stderr)
                text = serial.read_text(errors='replace') if serial.exists() else ''
                assert not any(marker in text for marker in forbidden), (name, serial)
                if all(marker in text for marker in required):
                    assert text.count(required[0]) == 1
                    time.sleep(1)
                    assert process.poll() is None
                    print('[PASS]', name, 'untrusted ShellWorker launch rejected; resources reclaimed; Headless runtime ready')
                    return
                time.sleep(0.1)
            raise RuntimeError((name, [marker for marker in required if marker not in text], serial))
        finally:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)


def main():
    global WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--registry', action='store_true', help='Test the isolated Registry negative acceptance image')
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path, required=True)
    args = parser.parse_args()
    if args.registry:
        WORK = ROOT / 'build/unified-runtime/registry/shell-worker-negative'
    firmware = args.firmware.resolve()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    if not firmware.is_file() or firmware.name != 'edk2-x86_64-code.fd' or not (firmware.parent / 'edk2-i386-vars.fd').is_file():
        parser.error('Expected EDK2 x64 firmware and variable store template')
    assert (WORK / 'headless.iso').is_file()
    run_case(args.qemu, None)
    run_case(args.qemu, firmware)
    print('[PASS] ShellWorker identity rejection BIOS and UEFI 2/2')


if __name__ == '__main__':
    main()
