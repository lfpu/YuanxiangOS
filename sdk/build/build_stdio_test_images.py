"""Package isolated standard stream acceptance images."""
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/unified-runtime/stdio'
NAMES = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService', 'StartupProbe', 'StdioProbe')


def main():
    kernel = WORK / 'kernel/kernel.bin'
    apps = [WORK / 'applications' / (name + '.xap') for name in NAMES]
    protected = [ROOT / 'build/x86_64/kernel.bin', ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', ROOT / 'build/ssh-deployment/test/yuanxiangos-hybrid-private.iso', kernel, *apps]
    def snapshot():
        return {path: hashlib.sha256(path.read_bytes()).digest() for path in protected}
    before = snapshot()
    assert b'[STDIO] RING3 STREAM WAIT PARTIAL EOF RECLAIM PASS' in kernel.read_bytes()
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for mode, entry in (('desktop', 0), ('headless', 5)):
        config = WORK / (mode + '.cfg')
        config.write_text(template.replace('set timeout=3', 'set timeout=0', 1).replace('set default=0', 'set default=' + str(entry), 1), encoding='utf-8')
        subprocess.run(['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', str(kernel), '--grub', str(config), '--output', str(WORK / (mode + '.iso')), '--efi-image', 'build/toolchain/efi.img', *map(str, apps)], cwd=ROOT, check=True)
        assert snapshot() == before, 'Protected artifact changed'
    print('[PASS] Standard stream Desktop and Headless hybrid images verified; protected artifacts unchanged')


if __name__ == '__main__':
    main()
