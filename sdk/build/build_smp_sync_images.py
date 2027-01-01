"""Build isolated BIOS QEMU SMP synchronization acceptance images."""
import subprocess
import sys
from pathlib import Path
from build_ap_startup_images import ROOT, digest, verify_fixture_elf

WORK = ROOT / 'build/runtime-acceptance/smp-sync'
KERNEL = ROOT / 'build/smp-sync/x86_64/kernel.bin'
PACKAGE_OPTIONS = [
    '--allow-ap-startup',
    '--allow-ap-multi-prepare',
    '--allow-ap-multi-memory',
    '--allow-ap-multi-context',
    '--allow-ap-multi-execute',
    '--allow-smp-sync',
]
BOOT_OPTION = 'yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.irq=apic yuanxiangos.runtime_probe=1'


def main():
    protected = [ROOT / path for path in (
        'build/x86_64/kernel.bin',
        'build/x86_64/yuanxiangos-hybrid.iso',
        'build/ap-startup/x86_64/kernel.bin',
        'build/ap-multi/x86_64/kernel.bin')]
    protected.extend(sorted((ROOT / 'build/runtime-acceptance/ap-startup').rglob('*.iso')))
    before = {path: digest(path) for path in protected}
    WORK.mkdir(parents=True, exist_ok=True)
    try:
        subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4',
                        'OUT=build/smp-sync/x86_64', 'SMP_FIXTURE=1',
                        'AP_STARTUP_FIXTURE=1', 'AP_MULTI_FIXTURE=1',
                        'ACPI_QEMU_FIXTURE=1', 'all', 'apps'],
                       cwd=ROOT, check=True)
        binary = KERNEL.read_bytes()
        verify_fixture_elf(binary, 7)
        assert b'[SMP-SYNC-FIXTURE]' in binary
        assert b'[SMP-MANAGER-AP] REAL CPL3 DISPATCH MIGRATION AND RECLAIM PASS' in binary
        assert b'[SMP-MANAGER-AP] NON-YIELDING PROCESS HARDWARE PREEMPTION PASS' in binary
        assert b'[SMP-MANAGER-AP] PERSISTENT X87 SSE CONTEXT AND SOURCE CPU RESTORATION PASS' in binary
        assert b'[AP-MULTI-PREPARE]' in binary
        subprocess.run([sys.executable, 'sdk/build/verify_ap_multi_multiboot.py',
                        str(KERNEL)], cwd=ROOT, check=True)
        template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
        applications = ['build/applications/x86_64/' + name + '.xap' for name in
                        ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo',
                         'Terminal', 'SSHService', 'ShellWorker')]
        for mode, entry in (('desktop', 0), ('headless', 5)):
            text = template.replace('set default=0', 'set default=' + str(entry), 1)
            text = text.replace('set timeout=3', 'set timeout=0', 1)
            lines = text.splitlines(keepends=True)
            modified = 0
            for index, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[index] = line.replace(';', ' ' + BOOT_OPTION + ';', 1)
                    modified += 1
            assert modified == 2
            config = WORK / (mode + '.cfg')
            config.write_text(''.join(lines), encoding='utf-8')
            subprocess.run([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64',
                            '--kernel', str(KERNEL), '--grub', str(config),
                            '--output', str(WORK / (mode + '.iso')),
                            *PACKAGE_OPTIONS, *applications], cwd=ROOT, check=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, 'Protected artifact changed: ' + str(path)
    print('[PASS] Independent SMP acceptance images; protected artifacts unchanged:', len(before))
    print('WARNING: disposable BIOS QEMU SMP acceptance images; never deploy')


if __name__ == '__main__':
    main()
