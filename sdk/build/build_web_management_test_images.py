"""Build isolated WebManagement acceptance images using disposable credentials."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-web-fixture'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hybrid', action='store_true')
    args = parser.parse_args()
    required = (WORK / 'fixture-password.txt', WORK / 'generated/web_fixture_configuration.h')
    if not all(path.is_file() for path in required):
        raise RuntimeError('Prepare disposable credentials with prepare_web_management_fixture.py first')
    run('make', '-f', 'Makefile.x86_64', 'OUT=build/phase73-web-fixture/kernel',
        'LWIP_EXPERIMENTAL=1', 'WEB_MANAGEMENT_FIXTURE=1', '-j4', 'all')
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for mode in ('desktop', 'headless'):
        config = template.replace('set timeout=3', 'set timeout=0', 1)
        config = config.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
        grub = WORK / (mode + '.cfg')
        grub.write_text(config, encoding='utf-8')
        command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                   '--kernel', WORK / 'kernel/kernel.bin', '--grub', grub,
                   '--output', WORK / (mode + '.iso'), '--allow-web-management-fixture']
        if args.hybrid:
            command += ['--efi-image', ROOT / 'build/toolchain/efi.img']
        run(*command, WORK / 'WebManagement.gapp')
        print('[PASS] Isolated WebManagement image:', mode, flush=True)


if __name__ == '__main__':
    main()
