"""Package isolated signed Ring3 update execution acceptance images."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update'
KERNEL = WORK / 'execution-kernel/kernel.bin'
STAGES = ('initialize', 'install', 'trial', 'confirm', 'fallback', 'recover', 'verify')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hybrid', action='store_true')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='headless')
    args = parser.parse_args()
    if not KERNEL.is_file():
        raise RuntimeError('Build dedicated execution fixture kernel first')
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    for mode in modes:
        for stage in STAGES:
            text = template.replace('set timeout=3', 'set timeout=0', 1)
            text = text.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
            lines = []
            modified = 0
            for line in text.splitlines(keepends=True):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    line = line.replace(';', ' yuanxiangos.update_execution=' + stage + ';', 1)
                    modified += 1
                lines.append(line)
            if modified != 2:
                raise RuntimeError('Unexpected GRUB boot entry count')
            stem = mode + '-execution-' + stage
            config = WORK / (stem + '.cfg')
            config.write_text(''.join(lines), encoding='utf-8')
            command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                       '--kernel', str(KERNEL), '--grub', str(config),
                       '--output', str(WORK / (stem + '.iso')), '--allow-update-fixture']
            if args.hybrid:
                command.extend(('--efi-image', 'build/toolchain/efi.img'))
            subprocess.run(command, cwd=ROOT, check=True)
            print('PASS: isolated signed execution image', stem, flush=True)


if __name__ == '__main__':
    main()
