"""Package native Windows SDK applications with the unchanged production kernel."""
import argparse
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORK = ROOT / 'build/developer-sdk/runtime'
BASE_APPS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService')
THIRD_PARTY = ('Hello-cli', 'Hello-gui', 'Hello-dual-mode', 'Hello-service')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--native-apps', required=True, type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    args = parser.parse_args()
    kernel = ROOT / 'build/x86_64/kernel.bin'
    efi = ROOT / 'build/toolchain/efi.img'
    production = [ROOT / 'build/applications/x86_64' / (name + '.xap') for name in BASE_APPS]
    native = [args.native_apps.resolve() / (name + '.xap') for name in THIRD_PARTY]
    protected = [kernel, efi, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', ROOT / 'build/ssh-deployment/test/yuanxiangos-hybrid-private.iso', *production, *native]
    before = {path: digest(path) for path in protected}
    WORK.mkdir(parents=True, exist_ok=True)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    assert 'set default=0' in template and 'set timeout=3' in template
    for mode, entry in (('desktop', 0), ('headless', 5)):
        if args.mode not in ('both', mode):
            continue
        config = WORK / (mode + '.cfg')
        text = template.replace('set default=0', 'set default=' + str(entry), 1).replace('set timeout=3', 'set timeout=0', 1)
        config.write_text(text, encoding='utf-8')
        subprocess.run([sys.executable, str(ROOT / 'sdk/build/package_iso.py'), '--arch', 'x86_64', '--kernel', str(kernel), '--grub', str(config), '--output', str(WORK / (mode + '.iso')), '--efi-image', str(efi), *map(str, production + native)], cwd=ROOT, check=True)
    assert {path: digest(path) for path in protected} == before, 'Protected artifact changed'
    print(f'[PASS] Independent {args.mode} image packaging with four native SDK applications; all protected inputs unchanged')


if __name__ == '__main__':
    main()
