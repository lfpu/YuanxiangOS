"""Package an isolated hybrid image for Terminal dynamic text reflow acceptance."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/terminal-reflow'


def main():
    apps = WORK / 'apps'
    production = ROOT / 'build/applications/x86_64'
    names = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'SSHService', 'HTTPService')
    images = [production / (name + '.gapp') for name in names]
    images += [apps / (name + '.gapp') for name in ('Terminal', 'ShellWorker', 'LogViewer')]
    assert all(path.is_file() for path in images)
    config = WORK / 'desktop.cfg'
    text = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    text = text.replace('set timeout=3', 'set timeout=0', 1)
    text = text.replace('set default=0', 'set default=2', 1)
    config.write_text(text, encoding='utf-8')
    subprocess.run(['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
        '--kernel', str(WORK / 'x86_64/kernel.bin'), '--grub', str(config),
        '--output', str(WORK / 'desktop.iso'), '--efi-image',
        'build/toolchain/efi.img', *map(str, images)], cwd=ROOT, check=True)
    subprocess.run(['sha256sum', '-c', str(WORK / 'protected.sha256')], cwd=ROOT, check=True)
    print('PASS: isolated Terminal reflow hybrid image; protected artifacts unchanged')


if __name__ == '__main__':
    main()
