"""Rebuild isolated SocketWait acceptance images from current sources."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase72-socket-wait'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    run('make', '-f', 'Makefile.x86_64', 'OUT=build/phase72-socket-wait/x86_64', 'LWIP_EXPERIMENTAL=1', 'LWIP_USER_PROBE=1', '-j4', 'all')
    run('make', '-C', 'apps/network_probe', 'ARCH=x86_64', 'OUT=../../build/phase72-socket-wait/apps/x86_64')
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for mode in ('desktop', 'headless'):
        config = template.replace('set timeout=3', 'set timeout=0', 1)
        config = config.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
        grub = WORK / (mode + '.cfg')
        grub.write_text(config, encoding='utf-8')
        run('python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', WORK / 'x86_64/kernel.bin', '--grub', grub, '--output', WORK / (mode + '.iso'), WORK / 'apps/x86_64/NetworkProbe.gapp')
        print('[PASS] Isolated SocketWait image:', mode, flush=True)


if __name__ == '__main__':
    main()
