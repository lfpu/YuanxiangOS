"""Package isolated Phase 7.3 TLS runtime acceptance images."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-tls'
KERNEL = WORK / 'kernel/kernel.bin'
PROBE = WORK / 'TLSProbe.gapp'


def main():
    if not KERNEL.is_file() or not PROBE.is_file():
        raise RuntimeError('Build isolated TLS kernel and probe first')
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for mode in ('desktop', 'headless'):
        config = template.replace('set timeout=3', 'set timeout=0', 1)
        config = config.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
        grub = WORK / (mode + '.cfg')
        grub.write_text(config, encoding='utf-8')
        subprocess.run([
            'python3', 'sdk/build/package_iso.py',
            '--arch', 'x86_64', '--kernel', str(KERNEL),
            '--grub', str(grub), '--output', str(WORK / (mode + '.iso')),
            '--allow-tls-runtime-probe', str(PROBE),
        ], cwd=ROOT, check=True)
        print('[PASS] Isolated TLS runtime image:', mode, flush=True)


if __name__ == '__main__':
    main()
