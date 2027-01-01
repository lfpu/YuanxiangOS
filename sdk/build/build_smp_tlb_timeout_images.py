"""Package isolated SMP TLB missing-delivery timeout acceptance images."""
import subprocess
import sys
from build_smp_sync_images import ROOT, WORK, KERNEL, PACKAGE_OPTIONS, BOOT_OPTION, digest


def main():
    output = WORK / 'tlb-timeout'
    protected = [ROOT / path for path in (
        'build/x86_64/kernel.bin',
        'build/x86_64/yuanxiangos-hybrid.iso',
        'build/ap-startup/x86_64/kernel.bin',
        'build/ap-multi/x86_64/kernel.bin')]
    protected.extend(sorted((ROOT / 'build/runtime-acceptance/ap-startup').rglob('*.iso')))
    protected.extend([KERNEL, WORK / 'desktop.iso', WORK / 'headless.iso',
                      WORK / 'desktop.cfg', WORK / 'headless.cfg'])
    assert all(path.is_file() for path in protected)
    before = {path: digest(path) for path in protected}
    output.mkdir(parents=True, exist_ok=True)
    try:
        binary = KERNEL.read_bytes()
        assert b'[SMP-TLB-TIMEOUT] RESOURCE RETENTION PASS' in binary
        assert b'[SMP-MANAGER-AP] REAL CPL3 DISPATCH MIGRATION AND RECLAIM PASS' in binary
        assert b'[SMP-MANAGER-AP] NON-YIELDING PROCESS HARDWARE PREEMPTION PASS' in binary
        assert b'[SMP-MANAGER-AP] PERSISTENT X87 SSE CONTEXT AND SOURCE CPU RESTORATION PASS' in binary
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
                    lines[index] = line.replace(';', ' ' + BOOT_OPTION +
                                                ' yuanxiangos.smp_tlb_timeout=1;', 1)
                    modified += 1
            assert modified == 2
            config = output / (mode + '.cfg')
            config.write_text(''.join(lines), encoding='utf-8')
            subprocess.run([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64',
                            '--kernel', str(KERNEL), '--grub', str(config),
                            '--output', str(output / (mode + '.iso')),
                            *PACKAGE_OPTIONS, '--allow-smp-tlb-timeout', *applications],
                           cwd=ROOT, check=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, 'Protected artifact changed: ' + str(path)
    print('[PASS] Independent TLB timeout images; protected artifacts unchanged:', len(before))
    print('WARNING: disposable BIOS QEMU TLB timeout acceptance images; never deploy')


if __name__ == '__main__':
    main()
