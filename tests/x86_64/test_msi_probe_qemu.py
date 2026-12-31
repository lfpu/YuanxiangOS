"""Verify conventional PCI MSI delivery using a disposable QEMU EDU device."""
import argparse
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/msi-probe'


def run_case(qemu, firmware, mode, machine):
    name = mode + '-' + machine + '-' + firmware.stem
    serial = WORK / (name + '.log')
    image = WORK / (mode + '.iso')
    assert image.is_file(), image
    serial.write_bytes(b'')
    required = [
        '[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED',
        '[IRQ] APIC BACKEND ACTIVE',
        '[IRQ] APIC PIT DELIVERY PASS',
        '[MSI-PROBE] START',
        '[MSI-PROBE] DISABLED BUS MASTER REJECTED PASS',
        '[MSI-PROBE] PCI MSI ENABLED',
        '[MSI-PROBE] 32 HARDWARE MESSAGES AND EOI PASS',
        '[MSI-PROBE] RETIRED VECTOR NO CALLBACK PASS',
        '[RUNTIME] READY ' + mode.upper(),
        '[PCI-INVENTORY-PROBE] THREE READ ONLY RESCANS PASS',
        '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP',
    ]
    with tempfile.TemporaryDirectory(prefix='msi-vars-', dir=WORK) as work:
        variables = Path(work) / 'vars.fd'
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        command = [str(qemu), '-machine', machine, '-cpu', 'max', '-m', '512',
                   '-smp', '1', '-cdrom', str(image), '-boot', 'd',
                   '-display', 'none', '-monitor', 'none', '-serial', 'file:' + str(serial),
                   '-no-reboot', '-no-shutdown', '-nic', 'none', '-device', 'edu',
                   '-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                   '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)]
        if mode == 'headless':
            command += ['-vga', 'none']
        with (WORK / (name + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 60
                while time.monotonic() < deadline:
                    text = serial.read_text(errors='replace')
                    assert process.poll() is None, str(serial)
                    if '[MSI-PROBE] FAIL' in text:
                        time.sleep(0.5)
                        raise RuntimeError(name + ': MSI probe failed; log=' + str(serial) + '\n' + serial.read_text(errors='replace')[-6000:])
                    if all(marker in text for marker in required):
                        break
                    time.sleep(0.1)
                else:
                    raise RuntimeError(name + ': missing ' + repr([m for m in required if m not in text]) + '; log=' + str(serial))
                time.sleep(2)
                text = serial.read_text(errors='replace')
                for marker in required:
                    assert text.count(marker) == 1, (name, marker)
                sequence = required[3:9]
                assert text.index(required[0]) < text.index(required[1]) < text.index(required[2]), name
                assert 'BSP ROUTE READBACK FAILED' not in text, name
                assert 'UNAUTHORIZED TARGET ACCEPTED' not in text, name
                positions = [text.index(marker) for marker in sequence]
                assert positions == sorted(positions), name
                for marker in ('[MSI-PROBE] FAIL', '[IRQ] UNEXPECTED APIC VECTOR',
                               '[IRQ] APIC ISR READ FAILED', '[IRQ] APIC ROLLBACK FAILED',
                               '[CPU] EXCEPTION FAILED', 'SELF TEST FAILED',
                               '[RUNTIME-PROBE] FAIL', '[PCI-INVENTORY-PROBE] FAIL'):
                    assert marker not in text, (name, marker)
                assert process.poll() is None
                assert '[VIRTIO-NET-IRQ] MSIX RX ACTIVE' not in text
                if mode == 'headless':
                    assert '[FB] READY' not in text
                print('[PASS]', name, '32 actual PCI MSI messages, EOI, retired vector isolation and runtime progress', flush=True)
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
    parser.add_argument('--qemu', required=True, type=Path)
    parser.add_argument('--firmware', required=True, type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--machine', choices=('pc', 'q35'), default='pc')
    args = parser.parse_args()
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        run_case(args.qemu.resolve(), args.firmware.resolve(), mode, args.machine)


if __name__ == '__main__':
    main()
