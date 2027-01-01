"""Package an independent ordinary AMD64 image for Files launch regression."""
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/files-launch-regression'
APPS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService')


def main():
    import argparse
    global WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, default=WORK)
    parser.add_argument('--apps-dir', type=Path, default=ROOT / 'build/applications/x86_64',
                        help='Explicit application directory matching the acceptance kernel')
    parser.add_argument('--extra-app', action='append', default=[], help='Additional isolated acceptance application name')
    args = parser.parse_args()
    WORK = args.work.resolve()
    names = APPS + tuple(args.extra_app)
    assert len(set(names)) == len(names)
    assert all(name.isascii() and name.isalnum() for name in names)
    apps = [args.apps_dir.resolve() / (name + '.xap') for name in names]
    protected = [ROOT / 'build/x86_64/kernel.bin', ROOT / 'build/x86_64/yuanxiangos-hybrid.iso',
                 ROOT / 'build/ssh-deployment/test/yuanxiangos-hybrid-private.iso', *apps]
    def snapshot():
        return {path: hashlib.sha256(path.read_bytes()).digest() for path in protected}
    before = snapshot()
    kernel = WORK / 'kernel/kernel.bin'
    assert kernel.is_file()
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    config = WORK / 'desktop.cfg'
    text = template.replace('set timeout=3', 'set timeout=0', 1)
    text = text.replace('set default=0', 'set default=2', 1)
    lines = []
    changed = 0
    for line in text.splitlines(keepends=True):
        if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
            line = line.replace(';', ' yuanxiangos.runtime_probe=1;', 1)
            changed += 1
        lines.append(line)
    assert changed == 2
    config.write_text(''.join(lines), encoding='utf-8')
    subprocess.run(['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                    '--kernel', str(kernel), '--grub', str(config),
                    '--output', str(WORK / 'desktop.iso'), '--efi-image',
                    'build/toolchain/efi.img', *map(str, apps)], cwd=ROOT, check=True)
    assert snapshot() == before, 'Protected artifact changed'
    print('PASS: independent Files launch regression hybrid image; protected artifacts unchanged', flush=True)


if __name__ == '__main__':
    main()
