"""Build isolated persistent transaction acceptance images."""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/block-write'
KERNEL = ROOT / 'build/block-write/x86_64/kernel.bin'
APPLICATIONS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker')
STAGES = ('initialize', 'update', 'verify')
INTERRUPTION_STAGES = ('interrupt1', 'interrupt2', 'interrupt3', 'verify-previous')
FILE_STAGES = ('files-initialize', 'files-update', 'files-verify')
STATE_STAGES = ('state-initialize', 'state-update', 'state-verify')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hybrid', action='store_true')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    group = parser.add_mutually_exclusive_group()
    group.add_argument('--interruption-only', action='store_true',
                       help='Build only the four interruption and recovery stages')
    group.add_argument('--files-only', action='store_true',
                       help='Build only the three persistent file acceptance stages')
    group.add_argument('--state-only', action='store_true',
                       help='Build only the three persistent service state stages')
    args = parser.parse_args()
    subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4',
                    'OUT=build/block-write/x86_64', 'BLOCK_WRITE_FIXTURE=1', 'all'],
                   cwd=ROOT, check=True)
    targets = ['apps']
    if args.hybrid:
        targets.append('efi-image')
    # Never propagate the fixture kernel OUT directory into application builds.
    subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4', *targets],
                   cwd=ROOT, check=True)
    kernel = KERNEL.read_bytes()
    for marker in (b'[BLOCK-WRITE-FIXTURE] AUTHORIZED',
                   b'[PERSISTENT-PROBE] INITIAL TRANSACTION FLUSH PASS',
                   b'[PERSISTENT-PROBE] UPDATED TRANSACTION FLUSH PASS',
                   b'[PERSISTENT-PROBE] UPDATED TRANSACTION RECOVERED PASS',
                   b'[PERSISTENT-PROBE] REAL RESET REATTACH RECOVERY PASS'):
        assert marker in kernel, marker
    WORK.mkdir(parents=True, exist_ok=True)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    assert 'yuanxiangos.block_write' not in template
    assert 'yuanxiangos.persistent_probe' not in template
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    for mode in modes:
        entry = 0 if mode == 'desktop' else 5
        if args.state_only:
            stages = STATE_STAGES
        elif args.files_only:
            stages = FILE_STAGES
        elif args.interruption_only:
            stages = INTERRUPTION_STAGES
        else:
            stages = STAGES
        for stage in stages:
            text = template.replace('set default=0', 'set default=' + str(entry), 1)
            text = text.replace('set timeout=3', 'set timeout=0', 1)
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    options = ' yuanxiangos.runtime_probe=1 yuanxiangos.block_write=fixture yuanxiangos.persistent_probe=' + stage
                    lines[i] = line.replace(';', options + ';', 1)
                    modified += 1
            assert modified == 2
            stem = mode + '-persistent-' + stage
            config = WORK / (stem + '.cfg')
            image = WORK / (stem + '.iso')
            config.write_text(''.join(lines), encoding='utf-8')
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(KERNEL),
                       '--grub', str(config), '--output', str(image), '--allow-block-write']
            if args.hybrid:
                command += ['--efi-image', 'build/toolchain/efi.img']
            command += ['build/applications/x86_64/' + app + '.xap' for app in APPLICATIONS]
            subprocess.run(command, cwd=ROOT, check=True)
            print('[PASS] Persistent acceptance image', stem, flush=True)
    print('[PASS] All requested persistent transaction images packaged', flush=True)


if __name__ == '__main__':
    main()
