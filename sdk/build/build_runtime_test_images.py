"""Build isolated runtime acceptance images without replacing deployment ISOs."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hybrid', action='store_true')
    parser.add_argument('--runtime-probe', action='store_true', help='Enable explicit background process diagnostics in acceptance images')
    parser.add_argument('--block-probe', action='store_true', help='Enable explicit read-only block device diagnostics')
    parser.add_argument('--apic', action='store_true', help='Request experimental APIC interrupt delivery in acceptance images')
    parser.add_argument('--clocksource', choices=('pit', 'hpet', 'invalid', 'conflict'),
                        help='Select a clock source request for isolated acceptance images')
    parser.add_argument('--clockfault', choices=('stall', 'regression', 'configuration'),
                        help='Build a separate fault-injection acceptance kernel and images')
    parser.add_argument('--clockevent', choices=('pit', 'calibrate', 'lapic', 'invalid', 'conflict'),
                        help='Select a clock event request for isolated acceptance images')
    parser.add_argument('--clockevent-fault', action='store_true', help='Build isolated LAPIC watchdog recovery fixture')
    parser.add_argument('--virtio-reset-fault', action='store_true', help='Build isolated VirtIO-blk reset confirmation failure fixture')
    parser.add_argument('--virtio-lifecycle', action='store_true', help='Build isolated network and GPU lifecycle acceptance kernel')
    parser.add_argument('--virtio-lifecycle-fault', action='store_true', help='Build isolated network and GPU reset confirmation fault kernel')
    parser.add_argument('--netirq', choices=('poll', 'intx', 'msix', 'invalid', 'conflict'), help='Select the experimental network IRQ boot policy')
    parser.add_argument('--netirq-fault', choices=('loss', 'unclaimed', 'claimed'), help='Build an isolated E1000 interrupt fault kernel')
    parser.add_argument('--virtio-net-irq-loss', action='store_true', help='Build an isolated VirtIO-net RX notification loss kernel')
    parser.add_argument('--pci-change', action='store_true', help='Build isolated PCI topology change acceptance images')
    parser.add_argument('--pci-fault', choices=('reset', 'missing', 'changed'), help='Select a safe PCI identity or reset fault simulation')
    parser.add_argument('--msi-probe', action='store_true', help='Build isolated ordinary PCI MSI hardware acceptance images')
    parser.add_argument('--net-stop-fault', choices=('irq',), help='Withhold IRQ teardown confirmation in the isolated lifecycle fault kernel')
    parser.add_argument('--watchdog-fault', action='store_true', help='Build isolated main-context watchdog stall acceptance images')
    parser.add_argument('--block-write', action='store_true', help='Build isolated disposable block write acceptance images')
    args = parser.parse_args()
    if args.block_write and (not args.runtime_probe or args.block_probe or args.apic or
            args.clocksource or args.clockevent or args.clockfault or args.clockevent_fault or
            args.virtio_reset_fault or args.virtio_lifecycle or args.virtio_lifecycle_fault or
            args.netirq or args.netirq_fault or args.virtio_net_irq_loss or args.pci_change or
            args.pci_fault or args.msi_probe or args.net_stop_fault or args.watchdog_fault):
        parser.error('--block-write requires --runtime-probe and excludes other experimental fixtures')
    if args.watchdog_fault and (not args.runtime_probe or args.block_probe or args.apic or
            args.clocksource or args.clockevent or args.clockfault or args.clockevent_fault or
            args.virtio_reset_fault or args.virtio_lifecycle or args.virtio_lifecycle_fault or
            args.netirq or args.netirq_fault or args.virtio_net_irq_loss or args.pci_change or
            args.pci_fault or args.msi_probe or args.net_stop_fault):
        parser.error('--watchdog-fault requires --runtime-probe and the default PIC/PIT policy without other experimental fixtures')
    if args.net_stop_fault and not args.virtio_lifecycle_fault:
        parser.error('--net-stop-fault requires --virtio-lifecycle-fault')
    if args.msi_probe and (not args.apic or not args.runtime_probe or not args.hybrid or
            args.block_probe or args.clocksource or args.clockevent or args.clockfault or
            args.clockevent_fault or args.virtio_reset_fault or args.virtio_lifecycle or
            args.virtio_lifecycle_fault or args.netirq or args.netirq_fault or
            args.virtio_net_irq_loss or args.pci_change or args.pci_fault):
        parser.error('--msi-probe requires --hybrid --apic --runtime-probe and excludes other experimental fixtures')
    if args.pci_fault and not args.pci_change:
        parser.error('--pci-fault requires --pci-change')
    if args.pci_change and (not args.runtime_probe or not args.block_probe or args.apic or args.clocksource or args.clockevent or args.clockfault or args.clockevent_fault or args.virtio_reset_fault or args.virtio_lifecycle or args.virtio_lifecycle_fault or args.netirq or args.netirq_fault or args.virtio_net_irq_loss):
        parser.error('--pci-change requires --runtime-probe --block-probe and excludes other experimental options')
    if (args.virtio_lifecycle or args.virtio_lifecycle_fault) and args.netirq:
        parser.error('Device lifecycle acceptance must use its dedicated directory and default network policy')
    if args.virtio_net_irq_loss and ((args.netirq, args.apic) not in (('intx', False), ('msix', True)) or not args.runtime_probe or args.netirq_fault or args.clockfault or args.clockevent_fault or args.virtio_reset_fault or args.virtio_lifecycle or args.virtio_lifecycle_fault or args.clocksource or args.clockevent or args.block_probe):
        parser.error('--virtio-net-irq-loss requires PIC with --netirq intx or APIC with --netirq msix, --runtime-probe and no other fixtures')
    if args.netirq_fault and (args.netirq != 'intx' or not args.runtime_probe or args.apic or args.clockfault or args.clockevent_fault or args.virtio_reset_fault or args.virtio_lifecycle or args.virtio_lifecycle_fault or args.clocksource or args.clockevent):
        parser.error('--netirq-fault requires PIC, --netirq intx, --runtime-probe and no other fixtures')
    if args.virtio_lifecycle_fault and (not args.runtime_probe or not args.block_probe or args.clockfault or args.clockevent_fault or args.virtio_reset_fault or args.virtio_lifecycle):
        parser.error('--virtio-lifecycle-fault requires --runtime-probe --block-probe and excludes other fixtures')
    if args.virtio_lifecycle and (not args.runtime_probe or not args.block_probe or args.clockfault or args.clockevent_fault or args.virtio_reset_fault):
        parser.error('--virtio-lifecycle requires --runtime-probe --block-probe and excludes fault fixtures')
    if args.virtio_reset_fault and (not args.block_probe or not args.runtime_probe or args.clockfault or args.clockevent_fault):
        parser.error('--virtio-reset-fault requires --block-probe --runtime-probe and excludes other fault fixtures')
    if args.clockevent_fault and (args.clockfault or not args.apic or args.clocksource != 'hpet' or args.clockevent != 'lapic' or not args.runtime_probe):
        parser.error('--clockevent-fault requires --apic --clocksource hpet --clockevent lapic --runtime-probe and excludes --clockfault')
    if args.clockevent == 'calibrate' and (not args.apic or args.clocksource != 'hpet'):
        parser.error('Calibration acceptance requires --apic --clocksource hpet')
    if args.clockfault and args.clocksource != 'hpet':
        parser.error('--clockfault requires --clocksource hpet')
    work = WORK / ('clock-fault-' + args.clockfault) if args.clockfault else WORK
    if args.watchdog_fault:
        work = WORK / 'watchdog-fault'
    if args.clockevent_fault:
        work = WORK / 'clock-event-fault'
    if args.virtio_reset_fault:
        work = WORK / 'virtio-reset-fault'
    if args.virtio_lifecycle:
        work = WORK / 'virtio-lifecycle'
    if args.virtio_lifecycle_fault:
        work = WORK / 'virtio-lifecycle-fault'
    if args.netirq:
        work = work / ('netirq-' + args.netirq + ('-apic' if args.apic else '-pic'))
    if args.netirq_fault:
        work = work / ('fault-' + args.netirq_fault)
    if args.virtio_net_irq_loss:
        work = work / 'fault-virtio-loss'
    if args.pci_change:
        work = WORK / 'pci-change'
    if args.msi_probe:
        work = WORK / 'msi-probe'
    if args.block_write:
        work = WORK / 'block-write'
    work.mkdir(parents=True, exist_ok=True)
    # Always build current sources before packaging acceptance images.
    # Otherwise a freshly generated ISO can silently contain a stale kernel.
    targets = ['all', 'apps']
    if args.hybrid:
        targets.append('efi-image')
    make_options = ['OUT=build/clock-fault/x86_64', 'CLOCK_SOURCE_FAULT_FIXTURE=1'] if args.clockfault else []
    kernel = 'build/clock-fault/x86_64/kernel.bin' if args.clockfault else 'build/x86_64/kernel.bin'
    if args.watchdog_fault:
        make_options = ['OUT=build/watchdog-fault/x86_64', 'WATCHDOG_FAULT_FIXTURE=1']
        kernel = 'build/watchdog-fault/x86_64/kernel.bin'
    if args.clockevent_fault:
        make_options = ['OUT=build/clock-event-fault/x86_64', 'CLOCK_EVENT_FAULT_FIXTURE=1']
        kernel = 'build/clock-event-fault/x86_64/kernel.bin'
    if args.virtio_reset_fault:
        make_options = ['OUT=build/virtio-reset-fault/x86_64', 'VIRTIO_RESET_FAULT_FIXTURE=1']
        kernel = 'build/virtio-reset-fault/x86_64/kernel.bin'
    if args.virtio_lifecycle:
        make_options = ['OUT=build/virtio-lifecycle/x86_64', 'VIRTIO_LIFECYCLE_FIXTURE=1']
        kernel = 'build/virtio-lifecycle/x86_64/kernel.bin'
    if args.virtio_lifecycle_fault:
        make_options = ['OUT=build/virtio-lifecycle-fault/x86_64', 'VIRTIO_LIFECYCLE_FAULT_FIXTURE=1']
        kernel = 'build/virtio-lifecycle-fault/x86_64/kernel.bin'
    if args.netirq_fault:
        out = 'build/netirq-fault-' + args.netirq_fault + '/x86_64'
        make_options = ['OUT=' + out, 'NETIRQ_FAULT_FIXTURE=' + args.netirq_fault]
        kernel = out + '/kernel.bin'
    if args.virtio_net_irq_loss:
        make_options = ['OUT=build/virtio-net-irq-loss/x86_64', 'VIRTIO_NET_IRQ_LOSS_FIXTURE=1']
        kernel = 'build/virtio-net-irq-loss/x86_64/kernel.bin'
    if args.pci_change:
        make_options = ['OUT=build/pci-change/x86_64', 'PCI_CHANGE_FIXTURE=1']
        kernel = 'build/pci-change/x86_64/kernel.bin'
    if args.msi_probe:
        make_options = ['OUT=build/msi-probe/x86_64', 'MSI_PROBE_FIXTURE=1']
        kernel = 'build/msi-probe/x86_64/kernel.bin'
    if args.block_write:
        make_options = ['OUT=build/block-write/x86_64', 'BLOCK_WRITE_FIXTURE=1']
        kernel = 'build/block-write/x86_64/kernel.bin'
    subprocess.run(['make', '-f', 'Makefile.x86_64', *make_options, *targets], cwd=ROOT, check=True)
    kernel_bytes = (ROOT / kernel).read_bytes()
    if args.block_write:
        assert b'[BLOCK-WRITE-FIXTURE] AUTHORIZED' in kernel_bytes
        assert b'[BLOCK-WRITE-FIXTURE] WRITE AND FLUSH PASS' in kernel_bytes
    else:
        assert b'[BLOCK-WRITE-FIXTURE]' not in kernel_bytes, 'Block write fixture leaked into normal kernel'
    assert b'[INIT] SERVICE REGISTRY SEALED' in kernel_bytes, 'Missing trusted service initialization in acceptance kernel'
    if args.msi_probe:
        assert b'[MSI-PROBE] 32 HARDWARE MESSAGES AND EOI PASS' in kernel_bytes
        assert b'[MSI-PROBE] RETIRED VECTOR NO CALLBACK PASS' in kernel_bytes
    else:
        assert b'[MSI-PROBE]' not in kernel_bytes, 'MSI probe leaked into normal kernel'
    if args.pci_change:
        assert b'[PCI-CHANGE-FIXTURE] ARMED' in kernel_bytes
        assert b'[PCI-CHANGE-FIXTURE] DEVICE DISCOVERY PASS' in kernel_bytes
    else:
        assert b'[PCI-CHANGE-FIXTURE]' not in kernel_bytes, 'PCI change fixture leaked into normal kernel'
    if args.virtio_net_irq_loss:
        for marker in (b'[VIRTIO-NET-IRQ-FAULT] RX NOTIFICATION SUPPRESSED',
                       b'[VIRTIO-NET-IRQ-FAULT] REAL RX WATCHDOG MISS',
                       b'[VIRTIO-NET-IRQ-FAULT] POST FALLBACK RX PASS'):
            assert marker in kernel_bytes, marker
    else:
        assert b'[VIRTIO-NET-IRQ-FAULT]' not in kernel_bytes, 'VirtIO-net IRQ loss fixture leaked into normal kernel'
    if args.netirq_fault:
        assert b'[NETIRQ-FAULT] POST FALLBACK RX PASS' in kernel_bytes
        if args.netirq_fault == 'loss':
            assert b'[NETIRQ-FAULT] RX NOTIFICATION MASKED' in kernel_bytes
            assert b'[NETIRQ-FAULT] REAL RX WATCHDOG MISS' in kernel_bytes
        else:
            assert b'[NETIRQ-FAULT] LEVEL SOURCE ASSERTED' in kernel_bytes
            assert b'[NETIRQ-FAULT] STORM ISOLATION PASS' in kernel_bytes
    else:
        assert b'[NETIRQ-FAULT]' not in kernel_bytes, 'Network IRQ fault fixture leaked into normal kernel'
    if args.virtio_lifecycle_fault:
        assert b'[VIRTIO-LIFECYCLE-FAULT] NET RESET CONFIRMATION WITHHELD' in kernel_bytes
        assert b'[VIRTIO-LIFECYCLE-FAULT] GPU RESET CONFIRMATION WITHHELD' in kernel_bytes
        assert b'[VIRTIO-LIFECYCLE-FAULT] NET QUARANTINE PASS' in kernel_bytes
        assert b'[VIRTIO-LIFECYCLE-FAULT] GPU QUARANTINE PASS' in kernel_bytes
        assert b'[E1000-LIFECYCLE-FAULT] RESET CONFIRMATION WITHHELD' in kernel_bytes
        assert b'[E1000-LIFECYCLE-FAULT] QUARANTINE PASS' in kernel_bytes
    else:
        assert b'[VIRTIO-LIFECYCLE-FAULT]' not in kernel_bytes, 'Network/GPU fault fixture leaked into non-fault kernel'
        assert b'[E1000-LIFECYCLE-FAULT]' not in kernel_bytes, 'E1000 lifecycle fault fixture leaked into non-fault kernel'
    if args.virtio_lifecycle:
        assert b'[VIRTIO-LIFECYCLE] NET THREE CYCLES PASS' in kernel_bytes
        assert b'[VIRTIO-LIFECYCLE] GPU THREE CYCLES PASS' in kernel_bytes
        assert b'[E1000-LIFECYCLE] THREE CYCLES PASS' in kernel_bytes
    else:
        assert b'[VIRTIO-LIFECYCLE]' not in kernel_bytes, 'VirtIO lifecycle fixture leaked into production kernel'
        assert b'[E1000-LIFECYCLE]' not in kernel_bytes, 'E1000 lifecycle fixture leaked into production kernel'
    if args.virtio_reset_fault:
        assert b'[VIRTIO-RESET-FAULT] RESET CONFIRMATION WITHHELD' in kernel_bytes
        assert b'[VIRTIO-RESET-FAULT] DMA RETAINED AND REBIND DENIED PASS' in kernel_bytes
    else:
        assert b'[VIRTIO-RESET-FAULT]' not in kernel_bytes, 'VirtIO reset fault fixture leaked into production kernel'
    if args.clockevent_fault:
        symbols = subprocess.check_output(['nm', '-C', kernel], cwd=ROOT, text=True)
        assert 'YuanxiangOS::Platform::ApicTimer::fault_test_run()' in symbols
        assert b'[CLOCK-EVENT-FAULT] INJECT LAPIC STOP' in kernel_bytes
    else:
        assert b'[CLOCK-EVENT-FAULT]' not in kernel_bytes, 'ClockEvent fault fixture leaked into normal kernel'
    if args.clockfault:
        symbols = subprocess.check_output(['nm', '-C', kernel], cwd=ROOT, text=True)
        assert 'YuanxiangOS::Platform::ClockSource::fault_test_poll()' in symbols, 'Missing fault fixture entry point'
        assert b'[CLOCK-FAULT] RUNTIME TEST ARMED' in (ROOT / kernel).read_bytes()
    else:
        assert b'[CLOCK-FAULT]' not in (ROOT / kernel).read_bytes(), 'Fault fixture leaked into production kernel'
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    applications = ['Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker', 'HTTPService']
    for name, entry in (('desktop', 0), ('headless', 5)):
        config = work / (name + '.cfg')
        text = template.replace('set default=0', 'set default=' + str(entry), 1)
        text = text.replace('set timeout=3', 'set timeout=0', 1)
        assert 'menuentry "YuanxiangOS Taichu x86-64 - Headless"' in text
        if args.runtime_probe:
            text = text.replace('multiboot2 /boot/kernel.bin yuanxiangos.mode=headless;', 'multiboot2 /boot/kernel.bin yuanxiangos.mode=headless yuanxiangos.runtime_probe=1;')
            text = text.replace('multiboot2 /boot/kernel.bin;', 'multiboot2 /boot/kernel.bin yuanxiangos.runtime_probe=1;')
            assert text.count('yuanxiangos.runtime_probe=1') == 2
        if args.block_probe:
            lines = text.splitlines(keepends=True)
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.block_probe=1;', 1)
            text = ''.join(lines)
            assert 'yuanxiangos.block_probe=1' in text
        if args.apic:
            lines = text.splitlines(keepends=True)
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.irq=apic;', 1)
            text = ''.join(lines)
            assert text.count('yuanxiangos.irq=apic') == 2
        if args.clocksource:
            request = {'pit': 'yuanxiangos.clocksource=pit',
                       'hpet': 'yuanxiangos.clocksource=hpet',
                       'invalid': 'yuanxiangos.clocksource=invalid',
                       'conflict': 'yuanxiangos.clocksource=hpet yuanxiangos.clocksource=pit'}[args.clocksource]
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' ' + request + ';', 1)
                    modified += 1
            assert modified == 2, 'Unexpected acceptance boot entry count'
            text = ''.join(lines)
        if args.clockfault:
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.clockfault=' + args.clockfault + ';', 1)
                    modified += 1
            assert modified == 2, 'Unexpected fault fixture boot entry count'
            text = ''.join(lines)
        if args.clockevent:
            request = {'pit': 'yuanxiangos.clockevent=pit',
                       'calibrate': 'yuanxiangos.clockevent=calibrate',
                       'lapic': 'yuanxiangos.clockevent=lapic',
                       'invalid': 'yuanxiangos.clockevent=invalid',
                       'conflict': 'yuanxiangos.clockevent=lapic yuanxiangos.clockevent=pit'}[args.clockevent]
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' ' + request + ';', 1)
                    modified += 1
            assert modified == 2, 'Unexpected clock event boot entry count'
            text = ''.join(lines)
        if args.netirq:
            request = {'poll': 'yuanxiangos.netirq=poll',
                       'intx': 'yuanxiangos.netirq=intx',
                   'msix': 'yuanxiangos.netirq=msix',
                       'invalid': 'yuanxiangos.netirq=invalid',
                       'conflict': 'yuanxiangos.netirq=intx yuanxiangos.netirq=poll'}[args.netirq]
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' ' + request + ';', 1)
                    modified += 1
            assert modified == 2, 'Unexpected network IRQ boot entry count'
            text = ''.join(lines)
        if args.pci_fault:
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.pcifault=' + args.pci_fault + ';', 1)
                    modified += 1
            assert modified == 2, 'Unexpected PCI fault boot entry count'
            text = ''.join(lines)
        if args.net_stop_fault:
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.netstopfault=irq;', 1)
                    modified += 1
            assert modified == 2, 'Unexpected network stop fault boot entry count'
            text = ''.join(lines)
            assert text.count('yuanxiangos.netstopfault=irq') == 2
        if args.watchdog_fault:
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.watchdogfault=stall;', 1)
                    modified += 1
            assert modified == 2
            text = ''.join(lines)
        if args.block_write:
            lines = text.splitlines(keepends=True)
            modified = 0
            for i, line in enumerate(lines):
                if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                    lines[i] = line.replace(';', ' yuanxiangos.block_write=fixture;', 1)
                    modified += 1
            assert modified == 2
            text = ''.join(lines)
        config.write_text(text, encoding='utf-8')
        command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', kernel, '--grub', str(config), '--output', str(work / (name + '.iso'))]
        if args.hybrid:
            command += ['--efi-image', 'build/toolchain/efi.img']
        if args.netirq_fault:
            command += ['--allow-netirq-fault', args.netirq_fault]
        if args.virtio_net_irq_loss:
            command += ['--allow-virtio-net-irq-loss']
        if args.watchdog_fault:
            command += ['--allow-watchdog-fault']
        if args.msi_probe:
            command += ['--allow-msi-probe']
        if args.pci_change:
            command += ['--allow-pci-change']
        if args.virtio_lifecycle or args.virtio_lifecycle_fault:
            command += ['--allow-device-lifecycle', 'fault' if args.virtio_lifecycle_fault else 'normal']
        if args.block_write:
            command += ['--allow-block-write']
        command += ['build/applications/x86_64/' + app + '.xap' for app in applications]
        subprocess.run(command, cwd=ROOT, check=True)
    print('[PASS] Isolated Desktop and Headless images packaged')


if __name__ == '__main__':
    main()
