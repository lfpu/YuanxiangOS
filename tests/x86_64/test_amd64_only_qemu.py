"""AMD64 migration regression using independently built payloads."""
import argparse
import subprocess
from pathlib import Path
import test_runtime_qemu as runtime

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/unified-runtime/compile-verification'
APPLICATIONS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'ShellWorker', 'HTTPService')


def package(mode, hybrid):
    text = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    assert text.count('set default=0') == 1
    assert text.count('set timeout=3') == 1
    text = text.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
    text = text.replace('set timeout=3', 'set timeout=0', 1)
    lines = text.splitlines(keepends=True)
    modified = 0
    for i, line in enumerate(lines):
        if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
            lines[i] = line.replace(';', ' yuanxiangos.runtime_probe=1;', 1)
            modified += 1
    assert modified == 2
    config = WORK / (mode + '.cfg')
    config.write_text(''.join(lines), encoding='utf-8')
    relative = WORK.relative_to(ROOT).as_posix()
    command = ['wsl', '-d', 'Ubuntu', '-e', 'python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', relative + '/kernel/kernel.bin', '--grub', relative + '/' + config.name, '--output', relative + '/' + mode + '.iso']
    if hybrid:
        command += ['--efi-image', 'build/toolchain/efi.img']
    command += [relative + '/applications/' + name + '.xap' for name in APPLICATIONS]
    subprocess.run(command, cwd=ROOT, check=True, timeout=240)


def main():
    global WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, default=WORK)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    args = parser.parse_args()
    WORK = args.work.resolve()
    WORK.relative_to(ROOT / 'build/unified-runtime')
    runtime.WORK = WORK
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    for mode in modes:
        package(mode, args.firmware is not None)
        for network in (False, True):
            runtime.run_case(args.qemu, mode, network, firmware=args.firmware, runtime_probe=True)
    print('[PASS] AMD64-only runtime regression', flush=True)


if __name__ == '__main__':
    main()
