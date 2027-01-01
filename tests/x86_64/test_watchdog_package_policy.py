"""Verify main-context watchdog acceptance kernels cannot enter production images."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    normal = ROOT / 'build/x86_64/kernel.bin'
    fixture = ROOT / 'build/watchdog-fault/x86_64/kernel.bin'
    work = ROOT / 'build/runtime-acceptance/watchdog-fault'
    grub = work / 'desktop.cfg'
    assert b'[WATCHDOG-FAULT]' not in normal.read_bytes()
    binary = fixture.read_bytes()
    for marker in (b'[WATCHDOG-FAULT] WITHHOLD MAIN CONTEXT CHECKPOINT',
                   b'[WATCHDOG-FAULT] REAL PIT STALL DETECTED',
                   b'[WATCHDOG-FAULT] RECOVERY AND COUNTERS PASS'):
        assert marker in binary, marker
    original = grub.read_text(encoding='utf-8')
    token = 'yuanxiangos.watchdogfault=stall'
    assert original.count(token) == 2
    passed = 0
    auth = ['--allow-watchdog-fault']
    protected = work / 'desktop.iso'
    original_digest = hashlib.sha256(protected.read_bytes()).digest()
    with tempfile.TemporaryDirectory(prefix='watchdog-package-policy-', dir=work) as directory:
        temporary = Path(directory)
        output = temporary / 'forbidden.iso'
        copied = temporary / 'kernel.bin'
        copied.write_bytes(binary)
        missing = temporary / 'missing.cfg'
        missing.write_text(original.replace(token, ''), encoding='utf-8')
        partial = temporary / 'partial.cfg'
        partial.write_text(original.replace(token, '', 1), encoding='utf-8')
        duplicate = temporary / 'duplicate.cfg'
        duplicate.write_text(original.replace(token, token + ' ' + token, 1), encoding='utf-8')
        conflict = temporary / 'conflict.cfg'
        conflict.write_text(original.replace(token, token + ' yuanxiangos.watchdogfault=off', 1), encoding='utf-8')
        invalid = temporary / 'invalid.cfg'
        invalid.write_text(original.replace(token, 'yuanxiangos.watchdogfault=invalid'), encoding='utf-8')
        cases = [
            ('no explicit authorization', fixture, grub, output, [], 'without explicit acceptance authorization'),
            ('invalid output directory', fixture, grub, output, auth, 'dedicated runtime acceptance directory'),
            ('invalid output filename', fixture, grub, work / 'forbidden.iso', auth, 'dedicated runtime acceptance directory'),
            ('production kernel with fixture authorization', normal, grub, output, auth, 'Invalid isolated watchdog fault kernel'),
            ('copied fixture outside authorized path', copied, grub, output, auth, 'Invalid isolated watchdog fault kernel'),
            ('conflicting SSH fixture', fixture, grub, output, auth + ['--allow-test-fixture'], 'conflicting authorization'),
            ('conflicting network IRQ fault', fixture, grub, output, auth + ['--allow-netirq-fault', 'loss'], 'conflicting authorization'),
            ('conflicting VirtIO IRQ fault', fixture, grub, output, auth + ['--allow-virtio-net-irq-loss'], 'conflicting authorization'),
            ('conflicting normal lifecycle fixture', fixture, grub, output, auth + ['--allow-device-lifecycle', 'normal'], 'conflicting authorization'),
            ('conflicting fault lifecycle fixture', fixture, grub, output, auth + ['--allow-device-lifecycle', 'fault'], 'conflicting authorization'),
            ('conflicting PCI topology fixture', fixture, grub, output, auth + ['--allow-pci-change'], 'conflicting authorization'),
            ('conflicting ordinary MSI fixture', fixture, grub, output, auth + ['--allow-msi-probe'], 'conflicting authorization'),
            ('wrong architecture', fixture, grub, output, auth + ['--arch', 'i386'], 'Invalid isolated watchdog fault kernel'),
            ('missing boot authorization', fixture, missing, protected, auth, 'explicit stall authorization'),
            ('partial boot authorization', fixture, partial, protected, auth, 'explicit stall authorization'),
            ('duplicate boot authorization', fixture, duplicate, protected, auth, 'explicit stall authorization'),
            ('conflicting boot authorization', fixture, conflict, protected, auth, 'explicit stall authorization'),
            ('invalid boot authorization', fixture, invalid, protected, auth, 'explicit stall authorization'),
            ('production kernel with fault boot option', normal, grub, output, [], 'forbidden in normal images'),
        ]
        assert not output.exists() and not (work / 'forbidden.iso').exists()
        for name, kernel, config, target, options, expected in cases:
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(kernel),
                       '--grub', str(config), '--output', str(target)]
            result = subprocess.run(command + options, cwd=ROOT, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            if target != protected:
                assert not target.exists(), (name, 'Unexpected ISO creation')
            assert hashlib.sha256(protected.read_bytes()).digest() == original_digest
            passed += 1
            print('[PASS]', name, flush=True)
    assert passed == len(cases)
    print(f'[PASS] Watchdog packaging isolation {passed}/{len(cases)}', flush=True)


if __name__ == '__main__':
    main()
