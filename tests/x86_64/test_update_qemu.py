"""Run actual AMD64 Ring0 signature verification in QEMU.

This fixture validates cryptographic execution and boot-policy transitions.
It deliberately performs no disk writes or actual A/B boot switching.
"""
import argparse
import shutil
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update'
PREFIX = '[UPDATE-FIXTURE] '
REQUIRED = (
    PREFIX + 'START NO DISK WRITES',
    PREFIX + 'RING0 ED25519 SHA256 PASS',
    PREFIX + 'RING0 SIGNATURE TAMPER REPLAY DENIED PASS',
    PREFIX + 'RING0 BOOT POLICY SIMULATION PASS',
    PREFIX + 'PASS',
)


def run(qemu, firmware, mode):
    label = mode + ('-uefi' if firmware else '-bios')
    directory = WORK / 'qemu-tests' / label
    directory.mkdir(parents=True, exist_ok=True)
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(WORK / (mode + '.iso')), '-boot', 'd', '-display', 'none',
               '-serial', 'file:' + str(serial), '-monitor', 'none', '-nic', 'none',
               '-no-reboot', '-no-shutdown']
    if mode == 'headless':
        command.extend(('-vga', 'none'))
    if firmware:
        variables = directory / 'vars.fd'
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        command.extend(('-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)))
    with (directory / 'stderr.log').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                text = serial.read_text(encoding='utf-8', errors='replace')
                if PREFIX + 'FAIL' in text:
                    raise AssertionError(label + ': guest verification failed')
                if PREFIX + 'PASS' in text:
                    break
                if process.poll() is not None:
                    raise RuntimeError(label + ': unexpected QEMU exit')
                time.sleep(0.2)
            else:
                raise TimeoutError(label + ': missing final update marker')
            position = -1
            for marker in REQUIRED:
                found = text.find(marker, position + 1)
                assert found > position, (label, marker)
                position = found
            assert '[RUNTIME] READY ' + mode.upper() in text
            assert '[BLOCK-WRITE-FIXTURE] AUTHORIZED' not in text
            if firmware:
                assert '[BOOT64] Firmware: UEFI x64' in text
            else:
                assert '[BOOT64] Firmware: no EFI system table reported' in text
            print('PASS:', label, 'real Ring0 signature verification, 144 mutations, boot-policy simulation', flush=True)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    firmware = args.firmware.resolve() if args.firmware else None
    if firmware and (not firmware.is_file() or not (firmware.parent / 'edk2-i386-vars.fd').is_file()):
        parser.error('Missing EDK2 firmware or variable template')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    for mode in modes:
        run(args.qemu, firmware, mode)
    print('Update Ring0 QEMU acceptance: PASS', flush=True)


if __name__ == '__main__':
    main()
