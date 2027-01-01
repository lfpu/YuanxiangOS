"""Build isolated Phase 7.2 HTTP acceptance images without replacing release artifacts."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase72-http'
APPS = ROOT / 'build/applications/x86_64'
HTTP = WORK / 'applications/x86_64/HTTPService.xap'
KERNEL = WORK / 'x86_64/kernel.bin'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hybrid', action='store_true')
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    run('make', '-f', 'Makefile.x86_64', 'OUT=build/phase72-http/x86_64', 'LWIP_EXPERIMENTAL=1', '-j4', 'all')
    run('make', '-C', 'apps/http_service', 'ARCH=x86_64', 'OUT=../../build/phase72-http/applications/x86_64')
    applications = [APPS / (name + '.xap') for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker')]
    applications.append(HTTP)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    # The release configuration explicitly enables HTTP. Normalize only the
    # isolated fixture template before constructing each policy test case.
    template = template.replace('multiboot2 /boot/kernel.bin yuanxiangos.http=on;', 'multiboot2 /boot/kernel.bin;')
    template = template.replace('multiboot2 /boot/kernel.bin yuanxiangos.mode=headless yuanxiangos.http=on;', 'multiboot2 /boot/kernel.bin yuanxiangos.mode=headless;')
    for mode in ('desktop', 'headless'):
        for policy, options in (('default-off', ''), ('enabled', ' yuanxiangos.http=on'), ('conflict', ' yuanxiangos.http=on yuanxiangos.http=off')):
            directory = WORK / mode / policy
            directory.mkdir(parents=True, exist_ok=True)
            config = template.replace('set timeout=3', 'set timeout=0', 1)
            config = config.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
            assert config.count('multiboot2 /boot/kernel.bin;') == 1
            assert config.count('multiboot2 /boot/kernel.bin yuanxiangos.mode=headless;') == 1
            config = config.replace('multiboot2 /boot/kernel.bin;', 'multiboot2 /boot/kernel.bin' + options + ';')
            config = config.replace('multiboot2 /boot/kernel.bin yuanxiangos.mode=headless;', 'multiboot2 /boot/kernel.bin yuanxiangos.mode=headless' + options + ';')
            grub = directory / 'grub.cfg'
            grub.write_text(config, encoding='utf-8')
            command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', KERNEL, '--grub', grub, '--output', directory / 'yuanxiangos.iso']
            if args.hybrid:
                command += ['--efi-image', ROOT / 'build/toolchain/efi.img']
            run(*command, *applications)
            print('[PASS] Isolated HTTP image:', mode, policy, flush=True)


if __name__ == '__main__':
    main()
