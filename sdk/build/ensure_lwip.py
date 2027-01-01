"""Verify or restore the pinned YuanxiangOS lwIP source dependency."""
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VENDOR = ROOT / 'build/vendor'
TARGET = VENDOR / 'lwip-2.2.1'
COMMIT = '77dcd25a72509eb83f72b033d219b1d40cd8eb95'
TAG = 'STABLE-2_2_1_RELEASE'
UPSTREAM = 'https://github.com/lwip-tcpip/lwip.git'


def git(path, *args):
    return subprocess.check_output(['git', '-C', str(path), *args], text=True).strip()


def verify(path):
    if not (path / '.git').exists():
        raise RuntimeError('lwIP Git metadata missing: ' + str(path))
    if git(path, 'rev-parse', 'HEAD') != COMMIT:
        raise RuntimeError('Unexpected lwIP source revision: ' + str(path))
    if git(path, 'status', '--porcelain', '--untracked-files=all'):
        raise RuntimeError('Local lwIP modifications detected; refusing to overwrite')
    for name in ('src/Filelists.mk', 'src/core/init.c', 'src/core/ipv4/dhcp.c', 'src/include/lwip/init.h', 'COPYING'):
        if not (path / name).is_file():
            raise RuntimeError('Missing lwIP dependency file: ' + name)


def main():
    if not shutil.which('git'):
        raise RuntimeError('Git is required to verify or restore lwIP')
    if TARGET.exists():
        verify(TARGET)
        print('[PASS] Pinned lwIP 2.2.1 dependency verified', flush=True)
        return
    VENDOR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='lwip-restore-', dir=VENDOR) as temporary:
        checkout = Path(temporary) / 'source'
        subprocess.run(['git', 'clone', '--depth', '1', '--branch', TAG, UPSTREAM, str(checkout)], check=True)
        verify(checkout)
        checkout.rename(TARGET)
    print('[PASS] Pinned lwIP 2.2.1 dependency restored', flush=True)


if __name__ == '__main__':
    main()
