"""Reject accidental publication of isolated device lifecycle acceptance kernels."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    normal = ROOT / 'build/x86_64/kernel.bin'
    production = normal.read_bytes()
    for marker in (b'[VIRTIO-LIFECYCLE]', b'[VIRTIO-LIFECYCLE-FAULT]',
                   b'[E1000-LIFECYCLE]', b'[E1000-LIFECYCLE-FAULT]'):
        assert marker not in production, marker
    passed = 0
    for mode in ('normal', 'fault'):
        variant = 'virtio-lifecycle-fault' if mode == 'fault' else 'virtio-lifecycle'
        kernel = ROOT / 'build' / variant / 'x86_64/kernel.bin'
        root = ROOT / 'build/runtime-acceptance' / variant
        grub = root / 'desktop.cfg'
        assert kernel.is_file() and grub.is_file()
        other = 'normal' if mode == 'fault' else 'fault'
        with tempfile.TemporaryDirectory(prefix='package-policy-', dir=root) as work:
            output = Path(work) / 'forbidden.iso'
            authorization = ['--allow-device-lifecycle', mode]
            cases = [
                ('missing authorization', kernel, [], 'without explicit acceptance authorization'),
                ('invalid output directory', kernel, authorization, 'dedicated runtime acceptance directory'),
                ('incorrect fixture authorization', kernel, ['--allow-device-lifecycle', other], 'Invalid isolated device lifecycle kernel'),
                ('production kernel with fixture authorization', normal, authorization, 'Invalid isolated device lifecycle kernel'),
                ('conflicting network fault authorization', kernel, authorization + ['--allow-netirq-fault', 'loss'], 'conflicting authorization'),
                ('conflicting SSH test authorization', kernel, authorization + ['--allow-test-fixture'], 'conflicting authorization'),
            ]
            for name, candidate, options, expected in cases:
                command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                           '--arch', 'x86_64', '--kernel', str(candidate),
                           '--grub', str(grub), '--output', str(output)]
                result = subprocess.run(command + options, cwd=ROOT, capture_output=True,
                                        text=True, timeout=30)
                assert result.returncode == 2, (mode, name, result.returncode, result.stderr)
                assert expected in result.stderr, (mode, name, result.stderr)
                assert not output.exists(), (mode, name, 'Unexpected ISO creation')
                passed += 1
                print('[PASS]', mode, name, flush=True)
    assert passed == 12
    print('[PASS] Device lifecycle packaging isolation 12/12', flush=True)


if __name__ == '__main__':
    main()
