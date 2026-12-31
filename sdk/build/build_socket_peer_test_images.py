"""Build isolated SocketPeer ABI acceptance images without replacing release artifacts."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-peer'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for direction, app_dir, app_name in (
        ('client', 'network_probe', 'NetworkProbe'),
        ('server', 'network_server_probe', 'NetworkServerProbe'),
    ):
        directory = WORK / direction
        directory.mkdir(parents=True, exist_ok=True)
        kernel_out = 'build/phase73-peer/' + direction + '/kernel'
        run('make', '-f', 'Makefile.x86_64', 'OUT=' + kernel_out,
            'LWIP_EXPERIMENTAL=1', 'LWIP_USER_PROBE=1',
            'LWIP_SERVER_PROBE=' + ('1' if direction == 'server' else '0'),
            '-j4', 'all')
        run('make', '-C', 'apps/' + app_dir, 'ARCH=x86_64',
            'OUT=../../build/phase73-peer/applications')
        for mode in ('desktop', 'headless'):
            config = template.replace('set timeout=3', 'set timeout=0', 1)
            config = config.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
            grub = directory / (mode + '.cfg')
            grub.write_text(config, encoding='utf-8')
            run('python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                '--kernel', ROOT / kernel_out / 'kernel.bin', '--grub', grub,
                '--output', directory / (mode + '.iso'),
                WORK / 'applications' / (app_name + '.gapp'))
            print('[PASS] Isolated SocketPeer image:', direction, mode, flush=True)


if __name__ == '__main__':
    main()
