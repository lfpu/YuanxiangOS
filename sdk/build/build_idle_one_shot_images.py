"""Build independent runtime idle one-shot acceptance images.

All kernels, GRUB configurations and ISOs use independent output paths.
Do not overwrite the deployment kernel or previous acceptance images.
"""
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/idle-one-shot'
OUT = 'build/idle-one-shot-fixture/x86_64'
KERNEL = ROOT / OUT / 'kernel.bin'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None


def main():
    protected = [ROOT / path for path in (
        'build/x86_64/kernel.bin',
        'build/x86_64/yuanxiangos-hybrid.iso',
        'build/ap-startup/x86_64/kernel.bin',
        'build/ap-multi/x86_64/kernel.bin',
        'build/smp-sync/x86_64/kernel.bin',
    )]
    protected += [path for path in sorted((ROOT / 'build/runtime-acceptance').rglob('*.iso'))
                  if WORK not in path.parents]
    before = {path: digest(path) for path in protected}
    assert all(before.values()), 'Missing protected baseline'
    WORK.mkdir(parents=True, exist_ok=True)
    try:
        subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4',
                        'OUT=' + OUT, 'IDLE_ONE_SHOT_FIXTURE=1', 'SMP_FIXTURE=0', 'AP_STARTUP_FIXTURE=0',
                        'AP_MULTI_FIXTURE=0', 'ACPI_QEMU_FIXTURE=0',
                        'STORAGE_WAIT_FIXTURE=0', 'LWIP_EXPERIMENTAL=1',
                        'all', 'apps', 'efi-image'], cwd=ROOT, check=True)
        binary = KERNEL.read_bytes()
        assert b'[APIC-ONE-SHOT] FOUR EVENTS REARM CANCEL AND PIT OWNERSHIP PASS' in binary
        assert b'[IDLE-ONE-SHOT-FIXTURE] AUTHORIZED PIT RETAINED' in binary
        assert b'[IDLE-ONE-SHOT] armed=' in binary
        assert b'[IDLE] entries=' in binary
        assert b' deferred=' in binary
        assert b'[PROC-SCHED] PRODUCTION FIFO CAPACITY GENERATION AND RETIREMENT PASS' in binary
        assert b'[INIT] SERVICE REGISTRY SEALED' in binary
        assert b'[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS' in binary
        for marker in (b'[SMP-SYNC-FIXTURE]', b'[SMP-MANAGER]', b'[SMP-MANAGER-AP]',
                       b'[SMP-MANAGER-DIAG]', b'[SMP-VMM]',
                       b'[SMP-ALLOC]', b'[SMP-TLB-TIMEOUT]', b'[AP-MULTI-PREPARE]',
                       b'[STORAGE-WAIT-FIXTURE]', b'[STORAGE-WAIT-FAULT]'):
            assert marker not in binary, ('Fixture leaked into production configuration', marker)
        symbols = subprocess.check_output(['nm', str(KERNEL)], cwd=ROOT, text=True)
        assert 'process_kernel_rsp' not in symbols
        assert 'RestrictedDispatch64' not in symbols
        for forbidden in ('ServiceRequests', 'proxy_requests', 'proxy_ready',
                          'proxy_served', 'service_proxy_request', 'exercise_proxy_bsp',
                          'ConcurrentProgram', 'concurrent_cpus',
                          'configure_storage_probe', 'fixture_withhold_read_completion',
                          'withhold_async_completion', 'withhold_async_reset_confirmation'):
            assert forbidden not in symbols, ('SMP service fixture leaked into production', forbidden)
        assert b'BSP LOG PROXY; 32 REQUESTS PER AP' not in binary
        assert 'ap_user_dispatch64' not in symbols
        assert 'ap_enter_user64' not in symbols
        for symbol in ('process_arm_return64', 'process_consume_return64',
                       'process_enter_user', 'process_return_kernel'):
            assert any(line.endswith(' ' + symbol) for line in symbols.splitlines()), symbol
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
                    lines[index] = line.replace(';', ' yuanxiangos.runtime_probe=1 yuanxiangos.irq=apic yuanxiangos.clocksource=hpet yuanxiangos.clockevent=calibrate yuanxiangos.idle_one_shot=1;', 1)
                    modified += 1
            assert modified == 2
            config = WORK / (mode + '.cfg')
            config.write_text(''.join(lines), encoding='utf-8')
            subprocess.run([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64',
                            '--kernel', str(KERNEL), '--grub', str(config), '--allow-idle-one-shot',
                            '--efi-image', 'build/toolchain/efi.img',
                            '--output', str(WORK / (mode + '.iso')), *applications],
                           cwd=ROOT, check=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, 'Protected artifact changed: ' + str(path)
        print('[PASS] Protected artifacts unchanged:', len(before))
    print('[PASS] Independent runtime idle one-shot acceptance images')


if __name__ == '__main__':
    main()
