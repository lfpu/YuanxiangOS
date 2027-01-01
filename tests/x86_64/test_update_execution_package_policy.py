"""Negative packaging acceptance for isolated signed update execution."""
import hashlib
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / 'build/phase74-update'
KERNEL = BASE / 'execution-kernel/kernel.bin'
STORAGE = BASE / 'storage-kernel/kernel.bin'
NORMAL = ROOT / 'build/x86_64/kernel.bin'
OUTPUT = BASE / 'headless-execution-confirm.iso'
CONFIG = BASE / 'headless-execution-confirm.cfg'
ALLOW = ['--allow-update-fixture']


def reject(name, kernel, output, config, flags, expected, apps=()):
    result = subprocess.run([
        'python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
        '--kernel', str(kernel), '--grub', str(config),
        '--output', str(output), *flags, *map(str, apps),
    ], cwd=ROOT, capture_output=True, text=True, timeout=30)
    if result.returncode == 0 or expected not in result.stderr:
        raise AssertionError(name + ': unexpected packaging result: ' + result.stderr[-1500:])
    print('[PASS]', name, flush=True)


def main():
    mismatch = 'Update fixture requires matching explicit authorization'
    invalid = 'Invalid isolated update verifier paths or conflicting authorization'
    operation = 'Update storage requires exact operation authorization'
    protected = [OUTPUT, NORMAL, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso',
                 BASE / 'headless-storage-trial.iso', KERNEL, STORAGE]
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in protected}
    with tempfile.TemporaryDirectory(prefix='execution-policy-', dir=BASE) as directory:
        work = Path(directory)
        reject('missing authorization', KERNEL, OUTPUT, CONFIG, [], mismatch)
        reject('normal kernel with authorization', NORMAL, OUTPUT, CONFIG, ALLOW, mismatch)
        reject('storage kernel with execution output', STORAGE, OUTPUT, CONFIG, ALLOW, invalid)
        reject('execution kernel with storage output', KERNEL, BASE / 'headless-storage-trial.iso', CONFIG, ALLOW, invalid)
        reject('wrong output directory', KERNEL, work / OUTPUT.name, CONFIG, ALLOW, invalid)
        reject('wrong output filename', KERNEL, BASE / 'unauthorized-execution.iso', CONFIG, ALLOW, invalid)
        reject('conflicting fixture flags', KERNEL, OUTPUT, CONFIG, ALLOW + ['--allow-block-write'], invalid)
        reject('additional application', KERNEL, OUTPUT, CONFIG, ALLOW, invalid,
               [ROOT / 'build/applications/x86_64/Terminal.xap'])
        text = CONFIG.read_text(encoding='utf-8')
        token = 'yuanxiangos.update_execution=confirm'
        assert text.count(token) == 2
        variants = (
            ('missing operation', text.replace(token, ''), operation),
            ('wrong operation', text.replace(token, 'yuanxiangos.update_execution=trial'), operation),
            ('duplicate operation', text.replace(token, token + ' ' + token), operation),
            ('missing operation in one entry', text.replace(token, '', 1), operation),
            ('mixed execution and storage', text.replace(token, token + ' yuanxiangos.update_storage=trial'), operation),
            ('conflicting local management', text.replace(token, token + ' yuanxiangos.serial_management=local'), 'Conflicting update storage boot authorization'),
        )
        for index, (name, config, expected) in enumerate(variants):
            path = work / ('invalid-' + str(index) + '.cfg')
            path.write_text(config, encoding='utf-8')
            reject(name, KERNEL, OUTPUT, path, ALLOW, expected)
        reject('execution argument in normal image', NORMAL, work / 'normal.iso', CONFIG, [],
               'Update storage authorization forbidden outside dedicated fixture images')
    after = {path: hashlib.sha256(path.read_bytes()).digest() for path in protected}
    assert before == after, 'Protected artifact unexpectedly modified'
    print('Update execution package policy: PASS 15/15; protected artifacts unchanged')


if __name__ == '__main__':
    main()
