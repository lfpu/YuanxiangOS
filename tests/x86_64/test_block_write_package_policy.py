"""Verify restricted block-write kernels cannot enter deployment images."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    normal = ROOT / 'build/x86_64/kernel.bin'
    fixture = ROOT / 'build/block-write/x86_64/kernel.bin'
    work = ROOT / 'build/runtime-acceptance/block-write'
    grub = work / 'desktop.cfg'
    protected = work / 'desktop.iso'
    token = 'yuanxiangos.block_write=fixture'
    auth = ['--allow-block-write']
    assert b'[BLOCK-WRITE-FIXTURE]' not in normal.read_bytes()
    binary = fixture.read_bytes()
    assert b'[BLOCK-WRITE-FIXTURE] AUTHORIZED' in binary
    assert b'[BLOCK-WRITE-FIXTURE] WRITE AND FLUSH PASS' in binary
    original = grub.read_text(encoding='utf-8')
    assert original.count(token) == 2
    digest = hashlib.sha256(protected.read_bytes()).digest()
    with tempfile.TemporaryDirectory(prefix='package-policy-', dir=work) as directory:
        temporary = Path(directory)
        output = temporary / 'forbidden.iso'
        copied = temporary / 'kernel.bin'
        copied.write_bytes(binary)
        cases = [
            ('missing explicit authorization', fixture, grub, output, [], 'without explicit acceptance authorization'),
            ('wrong output directory', fixture, grub, output, auth, 'dedicated acceptance directory'),
            ('wrong output filename', fixture, grub, work / 'forbidden.iso', auth, 'dedicated acceptance directory'),
            ('normal kernel with write authorization', normal, grub, output, auth, 'Invalid isolated block write kernel'),
            ('copied fixture kernel', copied, grub, output, auth, 'Invalid isolated block write kernel'),
            ('wrong architecture', fixture, grub, output, auth + ['--arch', 'i386'], 'Invalid isolated block write kernel'),
            ('normal kernel with write boot parameter', normal, grub, output, [], 'forbidden in normal images'),
        ]
        conflicts = [
            ['--allow-test-fixture'],
            ['--allow-netirq-fault', 'loss'],
            ['--allow-virtio-net-irq-loss'],
            ['--allow-device-lifecycle', 'normal'],
            ['--allow-device-lifecycle', 'fault'],
            ['--allow-pci-change'],
            ['--allow-msi-probe'],
            ['--allow-watchdog-fault'],
        ]
        for options in conflicts:
            cases.append(('conflict ' + ' '.join(options), fixture, grub, output,
                          auth + options, 'conflicting authorization'))
        variants = {
            'missing': original.replace(token, ''),
            'partial': original.replace(token, '', 1),
            'duplicate': original.replace(token, token + ' ' + token, 1),
            'conflict': original.replace(token, token + ' yuanxiangos.block_write=off', 1),
            'invalid': original.replace(token, 'yuanxiangos.block_write=invalid'),
        }
        for name, text in variants.items():
            config = temporary / (name + '.cfg')
            config.write_text(text, encoding='utf-8')
            cases.append((name + ' boot authorization', fixture, config, protected, auth,
                          'explicit authorization in both boot entries'))
        for name, kernel, config, target, options, expected in cases:
            if target != protected:
                assert not target.exists(), target
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(kernel),
                       '--grub', str(config), '--output', str(target)]
            result = subprocess.run(command + options, cwd=ROOT, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            if target != protected:
                assert not target.exists(), (name, 'Unexpected ISO creation')
            assert hashlib.sha256(protected.read_bytes()).digest() == digest
            print('[PASS]', name, flush=True)
    print(f'[PASS] Block write packaging isolation {len(cases)}/{len(cases)}', flush=True)


if __name__ == '__main__':
    main()
