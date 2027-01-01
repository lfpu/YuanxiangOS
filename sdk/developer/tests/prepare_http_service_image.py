"""Package the existing HTTP service compiled with native Windows LLVM.
Never replace production binaries or change supervisor authorization.
"""
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORK = ROOT / 'build/developer-sdk/runtime/http-acceptance'
BASE = ROOT / 'build/applications/x86_64'
NAMES = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    kernel = ROOT / 'build/x86_64/kernel.bin'
    native = ROOT / 'build/developer-sdk/runtime/native-http/HTTPService.xap'
    production = [BASE / (name + '.xap') for name in NAMES]
    protected = [kernel, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', ROOT / 'build/ssh-deployment/test/yuanxiangos-hybrid-private.iso', *production, native]
    before = {path: digest(path) for path in protected}
    assert digest(native) != digest(production[-1]), 'Expected independently compiled HTTPService'
    directory = WORK / 'headless/enabled'
    directory.mkdir(parents=True, exist_ok=True)
    config = directory / 'grub.cfg'
    text = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    assert 'yuanxiangos.mode=headless yuanxiangos.http=on' in text
    config.write_text(text.replace('set default=0', 'set default=5', 1).replace('set timeout=3', 'set timeout=0', 1), encoding='utf-8')
    subprocess.run([sys.executable, str(ROOT / 'sdk/build/package_iso.py'), '--arch', 'x86_64', '--kernel', str(kernel), '--grub', str(config), '--output', str(directory / 'yuanxiangos.iso'), *map(str, production[:-1] + [native])], cwd=ROOT, check=True)
    assert {path: digest(path) for path in protected} == before
    print('[PASS] Isolated native LLVM HTTPService image verified; original production binaries unchanged')


if __name__ == '__main__':
    main()
