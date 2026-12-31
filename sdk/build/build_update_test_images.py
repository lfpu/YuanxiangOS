"""Package isolated Phase 7.4 read-only verification acceptance images."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update'
KERNEL = WORK / 'kernel/kernel.bin'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hybrid', action='store_true')
    args = parser.parse_args()
    if not KERNEL.is_file():
        raise RuntimeError('Build isolated update kernel first')
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for mode in ('desktop', 'headless'):
        config = template.replace('set timeout=3', 'set timeout=0', 1)
        config = config.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
        grub = WORK / (mode + '.cfg')
        grub.write_text(config, encoding='utf-8')
        command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                   '--kernel', str(KERNEL), '--grub', str(grub),
                   '--output', str(WORK / (mode + '.iso')), '--allow-update-fixture']
        if args.hybrid:
            command.extend(('--efi-image', 'build/toolchain/efi.img'))
        subprocess.run(command, cwd=ROOT, check=True)
        print('PASS: isolated update verification image', mode, flush=True)


if __name__ == '__main__':
    main()
