from pathlib import Path
import subprocess
import shutil

ROOT = Path(__file__).resolve().parents[3]
UPSTREAM = ROOT / 'build/vendor/dropbear-2025.89'
OUT = ROOT / 'build/ssh-crypto-src'
COMMIT = '179de98f7b9584a309ffc48e39c61da940760740'


def main():
    if not UPSTREAM.exists():
        import tempfile
        UPSTREAM.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='dropbear-restore-', dir=UPSTREAM.parent) as temporary:
            checkout = Path(temporary) / 'source'
            subprocess.run(['git', 'clone', '--no-checkout', 'https://github.com/mkj/dropbear.git', str(checkout)], check=True)
            subprocess.run(['git', '-C', str(checkout), 'checkout', '--detach', COMMIT], check=True)
            revision = subprocess.check_output(['git', '-C', str(checkout), 'rev-parse', 'HEAD'], text=True).strip()
            if revision != COMMIT:
                raise RuntimeError('Unexpected restored Dropbear revision')
            checkout.rename(UPSTREAM)
    commit = subprocess.check_output(['git', '-C', str(UPSTREAM), 'rev-parse', 'HEAD'], text=True).strip()
    if commit != COMMIT:
        raise RuntimeError('Unexpected Dropbear source revision: ' + commit)
    if subprocess.check_output(['git', '-C', str(UPSTREAM), 'status', '--porcelain', '--untracked-files=no'], text=True).strip():
        raise RuntimeError('Tracked upstream files have local modifications')
    OUT.mkdir(parents=True, exist_ok=True)
    for name in ('curve25519.c', 'curve25519.h', 'dbrandom.h', 'dbmalloc.h'):
        shutil.copyfile(UPSTREAM / 'src' / name, OUT / name)
    shutil.copyfile(UPSTREAM / 'LICENSE', OUT / 'LICENSE')
    print('[PASS] Pinned upstream cryptographic source staged without algorithm changes')


if __name__ == '__main__':
    main()
