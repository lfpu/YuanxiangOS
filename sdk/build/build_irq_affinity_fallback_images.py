"""Package independent PIC and APIC fallback regression images."""
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / 'build/runtime-acceptance/irq-affinity'
KERNEL = ROOT / 'build/phase56-irq-affinity/x86_64/kernel.bin'
WORK = BASE / 'pic-fallback'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    protected = [KERNEL, ROOT / 'build/x86_64/kernel.bin',
                 ROOT / 'build/x86_64/yuanxiangos-hybrid.iso']
    protected.extend(path for path in (ROOT / 'build/runtime-acceptance').rglob('*.iso')
                     if WORK not in path.parents)
    applications = tuple(ROOT / 'build/applications/x86_64' / (name + '.xap')
                         for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo',
                                      'Terminal', 'SSHService', 'ShellWorker'))
    protected.extend(applications)
    before = {path: digest(path) for path in protected}
    assert b'THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED' in KERNEL.read_bytes()
    try:
        for policy in ('pic', 'apic'):
            output = WORK / policy
            output.mkdir(parents=True, exist_ok=True)
            for mode in ('desktop', 'headless'):
                source = (BASE / (mode + '.cfg')).read_text(encoding='utf-8')
                assert source.count('yuanxiangos.irq=apic;') == 2
                config = output / (mode + '.cfg')
                config.write_text(source.replace('yuanxiangos.irq=apic;',
                                  'yuanxiangos.irq=' + policy + ';'), encoding='utf-8')
                subprocess.run([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64',
                                '--kernel', str(KERNEL), '--grub', str(config),
                                '--efi-image', 'build/toolchain/efi.img',
                                '--output', str(output / (mode + '.iso')),
                                *map(str, applications)], cwd=ROOT, check=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, ('Protected artifact changed', path)
        print('[PASS] Protected artifacts unchanged:', len(before), flush=True)
    print('[PASS] Independent PIC and APIC fallback images', flush=True)


if __name__ == '__main__':
    main()
