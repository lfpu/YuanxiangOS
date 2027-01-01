"""Exercise HTTP supervisor metadata checks without modifying release images."""
import argparse
import subprocess
from pathlib import Path
import test_http_service_qemu as http

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build/unified-runtime/manifest-v2'
WORK = BUILD / 'http-acceptance'
APPLICATIONS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'ShellWorker', 'HTTPService')


def package(mode, policy, firmware):
    directory = WORK / mode / policy
    directory.mkdir(parents=True, exist_ok=True)
    text = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    assert text.count('set default=0') == 1
    assert text.count('set timeout=3') == 1
    assert text.count('yuanxiangos.http=on') == 2
    text = text.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
    text = text.replace('set timeout=3', 'set timeout=0', 1)
    if policy == 'default-off':
        text = text.replace(' yuanxiangos.http=on', '')
    elif policy == 'conflict':
        text = text.replace('yuanxiangos.http=on', 'yuanxiangos.http=on yuanxiangos.http=off')
    config = directory / 'grub.cfg'
    config.write_text(text, encoding='utf-8')
    def relative(path):
        return path.relative_to(ROOT).as_posix()
    command = ['wsl', '-d', 'Ubuntu', '-e', 'python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', relative(BUILD / 'kernel/kernel.bin'), '--grub', relative(config), '--output', relative(directory / 'yuanxiangos.iso')]
    if firmware:
        command += ['--efi-image', 'build/toolchain/efi.img']
    command += [relative(BUILD / 'applications' / (name + '.xap')) for name in APPLICATIONS]
    subprocess.run(command, cwd=ROOT, check=True, timeout=240)


def main():
    global BUILD, WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=BUILD,
                        help='Independent kernel and matching applications directory')
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    args = parser.parse_args()
    BUILD = args.build.resolve()
    if ROOT not in BUILD.parents:
        parser.error('--build must remain within the project directory')
    WORK = BUILD / 'http-acceptance'
    http.WORK = WORK
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    for mode in modes:
        for policy in ('enabled', 'default-off', 'conflict'):
            package(mode, policy, args.firmware)
            http.run_case(args.qemu, mode, policy, firmware=args.firmware)
    print('[PASS] Manifest V2 HTTP supervisor regression', flush=True)


if __name__ == '__main__':
    main()
