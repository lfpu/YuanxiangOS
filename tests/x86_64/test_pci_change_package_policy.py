"""Verify PCI topology acceptance kernels cannot enter production images."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    normal = ROOT / 'build/x86_64/kernel.bin'
    fixture = ROOT / 'build/pci-change/x86_64/kernel.bin'
    work = ROOT / 'build/runtime-acceptance/pci-change'
    grub = work / 'desktop.cfg'
    marker = b'[PCI-CHANGE-FIXTURE]'
    assert marker not in normal.read_bytes(), 'PCI fixture leaked into production kernel'
    binary = fixture.read_bytes()
    for required in (b'[PCI-CHANGE-FIXTURE] ARMED',
                     b'[PCI-CHANGE-FIXTURE] DEVICE DISCOVERY PASS',
                     b'[PCI-CHANGE-FIXTURE] ACTIVE REMOVAL ARMED',
                     b'[PCI-CHANGE-FIXTURE] ACTIVE BLOCK OFFLINE RESET AND DMA RELEASE PASS',
                     b'[PCI-CHANGE-FIXTURE] ACTIVE DEVICE REMOVED OFFLINE ID RETAINED PASS'):
        assert required in binary, required
    assert grub.is_file()
    passed = 0
    with tempfile.TemporaryDirectory(prefix='pci-package-policy-', dir=work) as directory:
        temporary = Path(directory)
        output = temporary / 'forbidden.iso'
        copied = temporary / 'kernel.bin'
        copied.write_bytes(binary)
        auth = ['--allow-pci-change']
        cases = [
            ('no explicit authorization', fixture, [], 'without explicit acceptance authorization'),
            ('invalid output directory', fixture, auth, 'dedicated runtime acceptance directory'),
            ('production kernel with fixture authorization', normal, auth, 'Invalid isolated PCI change kernel'),
            ('copied fixture outside authorized path', copied, auth, 'Invalid isolated PCI change kernel'),
            ('conflicting SSH fixture', fixture, auth + ['--allow-test-fixture'], 'conflicting authorization'),
            ('conflicting network IRQ fault', fixture, auth + ['--allow-netirq-fault', 'loss'], 'conflicting authorization'),
            ('conflicting VirtIO IRQ fault', fixture, auth + ['--allow-virtio-net-irq-loss'], 'conflicting authorization'),
            ('conflicting normal lifecycle fixture', fixture, auth + ['--allow-device-lifecycle', 'normal'], 'conflicting authorization'),
            ('conflicting fault lifecycle fixture', fixture, auth + ['--allow-device-lifecycle', 'fault'], 'conflicting authorization'),
        ]
        for name, kernel, options, expected in cases:
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(kernel),
                       '--grub', str(grub), '--output', str(output)]
            result = subprocess.run(command + options, cwd=ROOT, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            assert not output.exists(), (name, 'Unexpected ISO creation')
            passed += 1
            print('[PASS]', name, flush=True)
    assert passed == len(cases)
    print(f'[PASS] PCI change packaging isolation {passed}/{len(cases)}', flush=True)


if __name__ == '__main__':
    main()
