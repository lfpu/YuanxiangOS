"""Negative packaging tests for the isolated TLS runtime fixture."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = 'build/phase73-tls/'
KERNEL = BASE + 'kernel/kernel.bin'
PROBE = BASE + 'TLSProbe.gapp'
NORMAL = 'build/x86_64/kernel.bin'
OUTPUT = BASE + 'desktop.iso'
ALLOW = ['--allow-tls-runtime-probe']


def reject(name, kernel, output, flags, apps, expected):
    result = subprocess.run([
        'python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
        '--kernel', kernel, '--grub', BASE + 'desktop.cfg',
        '--output', output, *flags, *apps,
    ], cwd=ROOT, capture_output=True, text=True, timeout=20)
    if result.returncode == 0 or expected not in result.stderr:
        raise AssertionError(name + ': unexpected packaging result: ' + result.stderr[-1000:])
    print('[PASS]', name)


def main():
    mismatch = 'TLS runtime probe requires matching kernel'
    invalid = 'Invalid isolated TLS runtime paths'
    reject('missing authorization', KERNEL, OUTPUT, [], [PROBE], mismatch)
    reject('missing probe application', KERNEL, OUTPUT, ALLOW, [], mismatch)
    reject('normal kernel with TLS probe', NORMAL, OUTPUT, ALLOW, [PROBE], mismatch)
    reject('normal kernel without authorization', NORMAL, OUTPUT, [], [PROBE], mismatch)
    reject('wrong output directory', KERNEL, 'build/phase73-tls/fixtures/desktop.iso', ALLOW, [PROBE], invalid)
    reject('wrong image name', KERNEL, BASE + 'unauthorized.iso', ALLOW, [PROBE], invalid)
    reject('conflicting fixture authorization', KERNEL, OUTPUT, ALLOW + ['--allow-test-fixture'], [PROBE], invalid)
    reject('additional application', KERNEL, OUTPUT, ALLOW, [PROBE, 'build/applications/x86_64/Terminal.gapp'], invalid)
    print('TLS runtime package policy: PASS 8/8')


if __name__ == '__main__':
    main()
