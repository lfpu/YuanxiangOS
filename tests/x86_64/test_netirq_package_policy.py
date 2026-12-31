"""Verify that network IRQ fault kernels cannot enter ordinary deployment images."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    fault_root = ROOT / 'build/runtime-acceptance/netirq-intx-pic/fault-loss'
    kernel = ROOT / 'build/netirq-fault-loss/x86_64/kernel.bin'
    grub = fault_root / 'desktop.cfg'
    assert kernel.is_file(), kernel
    assert grub.is_file(), grub
    assert b'[NETIRQ-FAULT] RX NOTIFICATION MASKED' in kernel.read_bytes()
    with tempfile.TemporaryDirectory(prefix='package-policy-', dir=fault_root) as work:
        output = Path(work) / 'forbidden.iso'
        command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                   '--arch', 'x86_64', '--kernel', str(kernel),
                   '--grub', str(grub), '--output', str(output)]
        cases = [
            ('missing authorization', [],
             'Refusing to package a network IRQ fault kernel without explicit acceptance authorization'),
            ('invalid output directory', ['--allow-netirq-fault', 'loss'],
             'Fault images must remain in their dedicated runtime acceptance directory'),
            ('incorrect fault identity', ['--allow-netirq-fault', 'claimed'],
             'Invalid isolated network IRQ fault kernel'),
        ]
        for name, options, expected in cases:
            result = subprocess.run(command + options, cwd=ROOT,
                                    capture_output=True, text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            assert not output.exists(), (name, 'Unexpected ISO creation')
            print('[PASS] Network IRQ packaging policy:', name, flush=True)
    virtio_root = ROOT / 'build/runtime-acceptance/netirq-intx-pic/fault-virtio-loss'
    virtio_kernel = ROOT / 'build/virtio-net-irq-loss/x86_64/kernel.bin'
    normal_kernel = ROOT / 'build/x86_64/kernel.bin'
    assert virtio_kernel.is_file()
    assert normal_kernel.is_file()
    assert b'[VIRTIO-NET-IRQ-FAULT] RX NOTIFICATION SUPPRESSED' in virtio_kernel.read_bytes()
    assert b'[VIRTIO-NET-IRQ-FAULT]' not in normal_kernel.read_bytes()
    assert b'[NETIRQ-FAULT]' not in normal_kernel.read_bytes()
    with tempfile.TemporaryDirectory(prefix='package-policy-', dir=virtio_root) as work:
        output = Path(work) / 'forbidden.iso'
        config = virtio_root / 'desktop.cfg'
        cases = [
            ('VirtIO missing authorization', virtio_kernel, [],
             'Refusing to package a VirtIO-net IRQ fault kernel without explicit acceptance authorization'),
            ('VirtIO invalid output directory', virtio_kernel, ['--allow-virtio-net-irq-loss'],
             'VirtIO-net fault images must remain in their dedicated runtime acceptance directory'),
            ('VirtIO incorrect kernel identity', normal_kernel, ['--allow-virtio-net-irq-loss'],
             'Invalid isolated VirtIO-net IRQ loss kernel'),
            ('VirtIO conflicting fault authorization', virtio_kernel, ['--allow-virtio-net-irq-loss', '--allow-netirq-fault', 'loss'],
             'Invalid isolated VirtIO-net IRQ loss kernel'),
        ]
        for name, candidate, options, expected in cases:
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(candidate),
                       '--grub', str(config), '--output', str(output)]
            result = subprocess.run(command + options, cwd=ROOT,
                                    capture_output=True, text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            assert not output.exists(), (name, 'Unexpected ISO creation')
            print('[PASS] Network IRQ packaging policy:', name, flush=True)
    msix_root = ROOT / 'build/runtime-acceptance/netirq-msix-apic/fault-virtio-loss'
    assert (msix_root / 'desktop.cfg').is_file()
    with tempfile.TemporaryDirectory(prefix='package-policy-', dir=msix_root) as work:
        output = Path(work) / 'forbidden.iso'
        config = msix_root / 'desktop.cfg'
        for name, candidate, options, expected in cases:
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(candidate),
                       '--grub', str(config), '--output', str(output)]
            result = subprocess.run(command + options, cwd=ROOT,
                                    capture_output=True, text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            assert not output.exists(), (name, 'Unexpected ISO creation')
            print('[PASS] MSI-X packaging policy:', name, flush=True)
    print('[PASS] Network IRQ fault packaging isolation 11/11', flush=True)


if __name__ == '__main__':
    main()
