"""Negative packaging acceptance for WebManagement fixture isolation."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = 'build/phase73-web-fixture/'
KERNEL = BASE + 'kernel/kernel.bin'
APP = BASE + 'WebManagement.xap'
NORMAL = 'build/x86_64/kernel.bin'
OUTPUT = BASE + 'desktop.iso'
ALLOW = ['--allow-web-management-fixture']


def reject(name, kernel, output, flags, apps, expected):
    result = subprocess.run([
        'python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
        '--kernel', kernel, '--grub', BASE + 'desktop.cfg',
        '--output', output, *flags, *apps,
    ], cwd=ROOT, capture_output=True, text=True, timeout=30)
    if result.returncode == 0 or expected not in result.stderr:
        raise AssertionError(name + ': unexpected packaging result: ' + result.stderr[-1000:])
    print('[PASS]', name)


def main():
    mismatch = 'WebManagement fixture requires matching kernel'
    invalid = 'Invalid isolated WebManagement paths'
    protected = [ROOT / OUTPUT, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso']
    import hashlib
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in protected}
    reject('missing authorization', KERNEL, OUTPUT, [], [APP], mismatch)
    reject('missing application', KERNEL, OUTPUT, ALLOW, [], mismatch)
    reject('normal kernel with authorization', NORMAL, OUTPUT, ALLOW, [APP], mismatch)
    reject('normal kernel without authorization', NORMAL, OUTPUT, [], [APP], mismatch)
    reject('wrong output directory', KERNEL, BASE + 'generated/desktop.iso', ALLOW, [APP], invalid)
    reject('wrong output filename', KERNEL, BASE + 'unauthorized.iso', ALLOW, [APP], invalid)
    reject('conflicting fixture authorization', KERNEL, OUTPUT, ALLOW + ['--allow-test-fixture'], [APP], invalid)
    reject('additional application', KERNEL, OUTPUT, ALLOW, [APP, 'build/applications/x86_64/Terminal.xap'], invalid)
    after = {path: hashlib.sha256(path.read_bytes()).digest() for path in protected}
    assert before == after, 'Protected image unexpectedly modified'
    print('WebManagement package policy: PASS 8/8; protected images unchanged')


if __name__ == '__main__':
    main()
