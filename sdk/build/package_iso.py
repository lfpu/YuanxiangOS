"""Package YuanxiangOS applications into a GRUB ISO without rebuilding the kernel.
Run under Linux/WSL with grub-mkrescue, grub-script-check and xorriso installed.
"""
import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


import struct
def run(*args):
    subprocess.run([str(a) for a in args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--arch', choices=('x86_64',), default='x86_64')
    parser.add_argument('--kernel', required=True, type=Path)
    parser.add_argument('--grub', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--efi-image', type=Path, help='Append a FAT EFI system partition and EFI El Torito boot entry')
    parser.add_argument('applications', nargs='*', type=Path)
    parser.add_argument('--allow-test-fixture', action='store_true', help='Allow disposable SSH integration-test kernels only; never use for distribution')
    parser.add_argument('--ssh-config', type=Path, help='Explicit private SSH deployment configuration; never use for distributable images')
    parser.add_argument('--ssh-management', choices=('off', 'inspect', 'on'), default=None,
                        help='Explicit management authorization for a private SSH deployment only')
    parser.add_argument('--allow-netirq-fault', choices=('loss', 'unclaimed', 'claimed'), help='Allow only an isolated network IRQ acceptance image')
    parser.add_argument('--allow-virtio-net-irq-loss', action='store_true', help='Allow only an isolated VirtIO-net notification loss acceptance image')
    parser.add_argument('--allow-device-lifecycle', choices=('normal', 'fault'), help='Allow an isolated device lifecycle acceptance image only')
    parser.add_argument('--allow-pci-change', action='store_true', help='Allow isolated PCI topology change acceptance images only')
    parser.add_argument('--allow-msi-probe', action='store_true', help='Allow isolated QEMU EDU MSI acceptance images only')
    parser.add_argument('--allow-watchdog-fault', action='store_true', help='Allow only an isolated main-context watchdog acceptance image')
    parser.add_argument('--allow-block-write', action='store_true', help='Allow isolated disposable block write acceptance images only')
    parser.add_argument('--allow-ap-startup', action='store_true', help='Allow only an isolated BIOS QEMU AP startup acceptance image')
    parser.add_argument('--allow-ap-execute', action='store_true', help='Explicitly authorize the isolated one-AP execution experiment')
    parser.add_argument('--allow-ap-timeout', action='store_true', help='Explicitly authorize the isolated AP handshake timeout experiment')
    parser.add_argument('--allow-ap-multi-prepare', action='store_true', help='Explicitly authorize isolated seven-page BIOS QEMU loader acceptance')
    parser.add_argument('--allow-ap-multi-memory', action='store_true', help='Additionally authorize unpublished multi-AP page write and restore acceptance')
    parser.add_argument('--allow-ap-multi-context', action='store_true', help='Authorize isolated unpublished multi-AP context preparation')
    parser.add_argument('--allow-ap-multi-execute', action='store_true', help='Authorize isolated sequential multi-AP startup and parking')
    parser.add_argument('--allow-ap-multi-timeout', action='store_true', help='Authorize isolated multi-AP startup handshake timeout acceptance')
    parser.add_argument('--allow-smp-sync', action='store_true', help='Authorize isolated SMP synchronization acceptance only')
    parser.add_argument('--allow-smp-tlb-timeout', action='store_true', help='Authorize isolated SMP TLB missing-delivery timeout acceptance only')
    parser.add_argument('--allow-storage-wait', action='store_true', help='Authorize isolated Storage wait diagnostic images only')
    parser.add_argument('--allow-idle-one-shot', action='store_true', help='Authorize isolated runtime LAPIC one-shot acceptance only')
    parser.add_argument('--allow-tls-runtime-probe', action='store_true', help='Authorize isolated TLS runtime acceptance only')
    parser.add_argument('--allow-web-management-fixture', action='store_true', help='Authorize isolated WebManagement network acceptance only')
    parser.add_argument('--allow-update-fixture', action='store_true', help='Authorize isolated update verification acceptance only')
    args = parser.parse_args()
    if args.ssh_management is not None and not args.ssh_config:
        parser.error('SSH management policy requires a private SSH deployment')
    ssh_payload = None
    if args.ssh_config:
        deployment_root = Path('build/ssh-deployment').resolve()
        config_path = args.ssh_config.resolve()
        output_path = args.output.resolve()
        if args.arch != 'x86_64' or args.allow_test_fixture:
            parser.error('Private SSH deployment requires a standard AMD64 kernel')
        if deployment_root not in config_path.parents or deployment_root not in output_path.parents:
            parser.error('Private SSH configuration and ISO must remain inside build/ssh-deployment')
        if config_path.parent != output_path.parent:
            parser.error('Configuration and private ISO must belong to the same deployment')
        if not output_path.name.endswith('-private.iso'):
            parser.error('Private deployment ISO filename must end with -private.iso')
        if not any(app.name == 'SSHService.xap' for app in args.applications):
            parser.error('SSH deployment requires SSHService.xap')
        ssh_payload = config_path.read_bytes()
        if len(ssh_payload) != 104:
            parser.error('Invalid SSH deployment configuration size')
        version, port = struct.unpack_from('<II', ssh_payload)
        if version != 1 or not 1 <= port <= 65535 or not all(any(ssh_payload[i:i+32]) for i in (8, 40, 72)):
            parser.error('Invalid SSH deployment configuration')
        print('WARNING: private SSH deployment image contains host key material; never distribute or commit', flush=True)
    if not args.kernel.is_file() or not args.kernel.stat().st_size:
        parser.error('Missing kernel image')
    if len(args.applications) + (1 if ssh_payload is not None else 0) > 16:
        parser.error('At most 16 boot modules are supported, including private SSH configuration')
    elf_class, elf_machine = 2, 62
    module_command = 'module2'
    multiboot_check = '--is-x86-multiboot2'

    def native_elf(path):
        with path.open('rb') as stream:
            header = stream.read(20)
        return (len(header) == 20 and header[:4] == b'\x7fELF' and
                header[4] == elf_class and header[5] == 1 and
                struct.unpack_from('<H', header, 18)[0] == elf_machine)

    kernel_data = args.kernel.read_bytes()
    is_update_execution = b'[UPDATE-EXECUTION-FIXTURE]' in kernel_data
    is_update_fixture = b'[UPDATE-FIXTURE]' in kernel_data or is_update_execution
    if is_update_fixture != args.allow_update_fixture:
        parser.error('Update fixture requires matching explicit authorization')
    if args.allow_update_fixture:
        update_root = Path('build/phase74-update').resolve()
        conflicting = any(value for name, value in vars(args).items()
                          if name.startswith('allow_') and name != 'allow_update_fixture')
        is_update_storage = b'[UPDATE-STORAGE-FIXTURE]' in kernel_data
        update_stages = ('initialize', 'install', 'trial', 'rollback', 'verify')
        update_names = tuple(mode + '-storage-' + stage + '.iso'
                             for mode in ('desktop', 'headless') for stage in update_stages)
        if is_update_execution:
            execution_stages = ('initialize', 'install', 'trial', 'confirm', 'fallback', 'recover', 'verify')
            expected_update_kernel = update_root / 'execution-kernel/kernel.bin'
            permitted_names = tuple(mode + '-execution-' + stage + '.iso'
                                    for mode in ('desktop', 'headless') for stage in execution_stages)
            execution_markers = (
                b'[UPDATE-EXECUTION-FIXTURE] START',
                b'[UPDATE-EXECUTION-FIXTURE] SIGNED ELF INSTALLED PASS',
                b'[UPDATE-EXECUTION-FIXTURE] ATTEMPT DURABLE BEFORE EXECUTION PASS',
                b'[UPDATE-EXECUTION-FIXTURE] DISPATCH EXIT REAP PMM PASS',
                b'[UPDATE-EXECUTION-FIXTURE] EXECUTED CANDIDATE CONFIRMED PASS',
            )
            if not is_update_storage or not all(marker in kernel_data for marker in execution_markers):
                parser.error('Incomplete isolated update execution fixture')
        else:
            expected_update_kernel = update_root / ('storage-kernel/kernel.bin' if is_update_storage else 'kernel/kernel.bin')
            permitted_names = update_names if is_update_storage else ('desktop.iso', 'headless.iso')
        if (args.arch != 'x86_64' or args.ssh_config or conflicting or args.applications or
                args.kernel.resolve() != expected_update_kernel or
                args.output.resolve().parent != update_root or
                args.output.name not in permitted_names):
            parser.error('Invalid isolated update verifier paths or conflicting authorization')
        required_update_markers = (
            b'[UPDATE-FIXTURE] START NO DISK WRITES',
            b'[UPDATE-FIXTURE] RING0 ED25519 SHA256 PASS',
            b'[UPDATE-FIXTURE] RING0 SIGNATURE TAMPER REPLAY DENIED PASS',
            b'[UPDATE-FIXTURE] RING0 BOOT POLICY SIMULATION PASS',
        )
        if not all(marker in kernel_data for marker in required_update_markers):
            parser.error('Incomplete update verification fixture')
        print('WARNING: disposable update verification fixture; never distribute or deploy', flush=True)
    is_web_fixture = b'[WEB-MANAGEMENT-FIXTURE]' in kernel_data
    has_web_application = any(app.name.lower() == 'webmanagement.xap' for app in args.applications)
    if is_web_fixture != args.allow_web_management_fixture or has_web_application != args.allow_web_management_fixture:
        parser.error('WebManagement fixture requires matching kernel, application and explicit authorization')
    if args.allow_web_management_fixture:
        web_root = Path('build/phase73-web-fixture').resolve()
        conflicting = any(value for name, value in vars(args).items()
                          if name.startswith('allow_') and name != 'allow_web_management_fixture')
        if (args.arch != 'x86_64' or args.ssh_config or conflicting or
                args.kernel.resolve() != web_root / 'kernel/kernel.bin' or
                args.output.resolve().parent != web_root or
                args.output.name not in ('desktop.iso', 'headless.iso') or
                len(args.applications) != 1 or
                args.applications[0].resolve() != web_root / 'WebManagement.xap'):
            parser.error('Invalid isolated WebManagement paths or conflicting authorization')
        print('WARNING: disposable WebManagement fixture contains test credentials and synthetic UTC; never distribute or deploy', flush=True)
    is_tls_runtime_probe = b'[TLS-RUNTIME-FIXTURE]' in kernel_data
    has_tls_probe = any(app.name.lower() == 'tlsprobe.xap' for app in args.applications)
    if is_tls_runtime_probe != args.allow_tls_runtime_probe or has_tls_probe != args.allow_tls_runtime_probe:
        parser.error('TLS runtime probe requires matching kernel, application and explicit authorization')
    if args.allow_tls_runtime_probe:
        tls_root = Path('build/phase73-tls').resolve()
        conflicting = any(value for name, value in vars(args).items()
                          if name.startswith('allow_') and name != 'allow_tls_runtime_probe')
        if (args.arch != 'x86_64' or args.ssh_config or conflicting or
                args.kernel.resolve() != tls_root / 'kernel/kernel.bin' or
                args.output.resolve().parent != tls_root or
                args.output.name not in ('desktop.iso', 'headless.iso') or
                len(args.applications) != 1 or
                args.applications[0].resolve() != tls_root / 'TLSProbe.xap'):
            parser.error('Invalid isolated TLS runtime paths or conflicting authorization')
    is_idle_one_shot = b'[IDLE-ONE-SHOT-FIXTURE]' in kernel_data
    if is_idle_one_shot != args.allow_idle_one_shot:
        parser.error('Runtime idle one-shot requires matching explicit authorization')
    if args.allow_idle_one_shot:
        expected_kernel = Path('build/idle-one-shot-fixture/x86_64/kernel.bin').resolve()
        expected_root = Path('build/runtime-acceptance/idle-one-shot').resolve()
        output = args.output.resolve()
        conflicting = any(value for name, value in vars(args).items()
                          if name.startswith('allow_') and name != 'allow_idle_one_shot')
        if (args.arch != 'x86_64' or args.kernel.resolve() != expected_kernel or
                args.ssh_config or conflicting or output.parent != expected_root or
                output.name not in ('desktop.iso', 'headless.iso')):
            parser.error('Invalid isolated runtime idle one-shot paths or conflicting authorization')
    is_storage_irq = b'[STORAGE-IRQ-FIXTURE]' in kernel_data
    is_storage_wait = b'[STORAGE-WAIT-FIXTURE]' in kernel_data
    if is_storage_irq and not is_storage_wait:
        parser.error('Incomplete Storage IRQ diagnostic kernel')
    if is_storage_wait != args.allow_storage_wait:
        parser.error('Storage wait fixture requires matching explicit authorization')
    if args.allow_storage_wait:
        variant = 'storage-irq' if is_storage_irq else 'storage-wait'
        expected_kernel = Path('build/' + variant + '-fixture/x86_64/kernel.bin').resolve()
        expected_root = Path('build/runtime-acceptance/' + variant).resolve()
        output = args.output.resolve()
        conflicting = any(value for name, value in vars(args).items()
                          if name.startswith('allow_') and name != 'allow_storage_wait')
        if (args.arch != 'x86_64' or args.kernel.resolve() != expected_kernel or
                args.ssh_config or conflicting or output.parent != expected_root or
                output.name not in ('desktop.iso', 'headless.iso')):
            parser.error('Invalid isolated Storage wait fixture paths or conflicting authorization')
        if b'[STORAGE-WAIT] 32 RING3 BLOCK WAKE COPY CANCEL RECLAIM PASS' not in kernel_data:
            parser.error('Incomplete Storage wait diagnostic kernel')
        print('WARNING: isolated Storage wait diagnostic image; never distribute or deploy', flush=True)
    is_smp_sync = b'[SMP-SYNC-FIXTURE]' in kernel_data
    if args.allow_smp_tlb_timeout and not (args.allow_smp_sync and is_smp_sync):
        parser.error('TLB timeout requires isolated SMP synchronization authorization')
    if args.allow_smp_tlb_timeout and b'[SMP-TLB-TIMEOUT] RESOURCE RETENTION PASS' not in kernel_data:
        parser.error('TLB timeout acceptance entry missing from the kernel')
    if is_smp_sync != args.allow_smp_sync:
        parser.error('SMP kernel requires matching explicit SMP synchronization authorization')
    if args.allow_smp_sync and not (args.allow_ap_startup and args.allow_ap_multi_prepare and args.allow_ap_multi_memory and args.allow_ap_multi_context and args.allow_ap_multi_execute):
        parser.error('SMP synchronization requires all multi-AP startup prerequisites')
    if args.allow_smp_sync and (args.allow_ap_multi_timeout or args.allow_ap_execute or args.allow_ap_timeout):
        parser.error('SMP synchronization forbids conflicting AP execution or timeout authorization')
    is_ap_multi = b'[AP-MULTI-PREPARE]' in kernel_data
    is_ap_startup = is_ap_multi or b'[AP-STARTUP-FIXTURE]' in kernel_data
    if is_ap_multi != args.allow_ap_multi_prepare:
        parser.error('Multi-AP kernel requires matching explicit multi-prepare authorization')
    if args.allow_ap_multi_prepare and (not args.allow_ap_startup or args.allow_ap_execute or args.allow_ap_timeout):
        parser.error('Multi-AP preparation requires startup authorization and forbids execution or timeout authorization')
    if args.allow_ap_multi_timeout and not (args.allow_ap_startup and args.allow_ap_multi_prepare and args.allow_ap_multi_memory and args.allow_ap_multi_context and args.allow_ap_multi_execute):
        parser.error('Multi-AP timeout requires all multi-AP preparation and execution authorizations')
    if args.allow_ap_multi_timeout and b'[AP-MULTI-TIMEOUT] REAL PIT DEADLINE PASS; ALL PUBLISHED RESOURCES RETAINED' not in kernel_data:
        parser.error('Multi-AP timeout acceptance entry missing from the kernel')
    if args.allow_ap_multi_execute and not (args.allow_ap_startup and args.allow_ap_multi_prepare and args.allow_ap_multi_memory and args.allow_ap_multi_context):
        parser.error('Multi-AP execution requires startup, multi-prepare, multi-memory and multi-context authorization')
    if args.allow_ap_multi_execute and not args.allow_smp_sync and b'[AP-MULTI-EXECUTE] ALL TARGET APS PARKED; BSP SCHEDULER RETAINED' not in kernel_data:
        parser.error('Multi-AP execution entry missing from the kernel')
    if args.allow_ap_multi_context and not (args.allow_ap_startup and args.allow_ap_multi_prepare and args.allow_ap_multi_memory):
        parser.error('Multi-AP context acceptance requires startup, multi-prepare and multi-memory authorization')
    if args.allow_ap_multi_context and not args.allow_smp_sync and b'[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED' not in kernel_data:
        parser.error('Multi-AP context acceptance entry missing from the kernel')
    if args.allow_ap_multi_memory and not (args.allow_ap_startup and args.allow_ap_multi_prepare):
        parser.error('Multi-AP memory acceptance requires startup and multi-prepare authorization')
    if args.allow_ap_multi_memory and not args.allow_smp_sync and b'[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS' not in kernel_data:
        parser.error('Multi-AP memory acceptance entry missing from the kernel')
    if args.allow_ap_timeout and not (args.allow_ap_startup and args.allow_ap_execute):
        parser.error('AP timeout requires isolated AP startup and execution authorization')
    if args.allow_ap_timeout and b'[AP-TIMEOUT] REAL PIT DEADLINE AND RESOURCE RETENTION PASS' not in kernel_data:
        parser.error('AP timeout test entry missing from the acceptance kernel')
    if args.allow_ap_execute and not args.allow_ap_startup:
        parser.error('AP execution requires isolated AP startup authorization')
    if args.allow_ap_execute and b'[AP-EXECUTE] ONE AP PARKED; BSP SCHEDULER RETAINED' not in kernel_data:
        parser.error('AP execution entry missing from the acceptance kernel')
    if is_ap_startup and not args.allow_ap_startup:
        parser.error('Refusing to package an AP startup fixture without explicit acceptance authorization')
    if args.allow_ap_startup:
        expected_kernel = Path('build/smp-sync/x86_64/kernel.bin' if args.allow_smp_sync else
                               'build/ap-multi/x86_64/kernel.bin' if args.allow_ap_multi_prepare else
                               'build/ap-startup/x86_64/kernel.bin').resolve()
        expected_root = Path('build/runtime-acceptance/smp-sync/tlb-timeout' if args.allow_smp_tlb_timeout else
                             'build/runtime-acceptance/smp-sync' if args.allow_smp_sync else
                             'build/runtime-acceptance/ap-startup/multi-timeout' if args.allow_ap_multi_timeout else
                             'build/runtime-acceptance/ap-startup/multi-execute' if args.allow_ap_multi_execute else
                             'build/runtime-acceptance/ap-startup/multi-context' if args.allow_ap_multi_context else
                             'build/runtime-acceptance/ap-startup/multi-memory' if args.allow_ap_multi_memory else
                             'build/runtime-acceptance/ap-startup/multi-prepare' if args.allow_ap_multi_prepare else
                             'build/runtime-acceptance/ap-startup/timeout' if args.allow_ap_timeout else
                             'build/runtime-acceptance/ap-startup/execute' if args.allow_ap_execute else
                             'build/runtime-acceptance/ap-startup').resolve()
        output = args.output.resolve()
        if (not is_ap_startup or args.arch != 'x86_64' or
                args.kernel.resolve() != expected_kernel or args.efi_image or
                args.ssh_config or args.allow_test_fixture or args.allow_netirq_fault or
                args.allow_virtio_net_irq_loss or args.allow_device_lifecycle or
                args.allow_pci_change or args.allow_msi_probe or
                args.allow_watchdog_fault or args.allow_block_write):
            parser.error('Invalid isolated AP startup kernel or conflicting authorization')
        if output.parent != expected_root or output.name not in ('desktop.iso', 'headless.iso'):
            parser.error('AP startup images must remain inside their dedicated acceptance directory')
        print('WARNING: isolated BIOS QEMU AP startup acceptance image; never distribute or deploy', flush=True)
    is_block_write = b'[BLOCK-WRITE-FIXTURE]' in kernel_data
    if is_block_write and not args.allow_block_write:
        parser.error('Refusing to package a writable block fixture without explicit acceptance authorization')
    if args.allow_block_write:
        expected_kernel = Path('build/block-write/x86_64/kernel.bin').resolve()
        expected_root = Path('build/runtime-acceptance/block-write').resolve()
        output = args.output.resolve()
        if (not is_block_write or args.arch != 'x86_64' or
                args.kernel.resolve() != expected_kernel or
                args.ssh_config or args.allow_test_fixture or args.allow_netirq_fault or
                args.allow_virtio_net_irq_loss or args.allow_device_lifecycle or
                args.allow_pci_change or args.allow_msi_probe or args.allow_watchdog_fault):
            parser.error('Invalid isolated block write kernel or conflicting authorization')
        persistent_names = tuple(mode + '-persistent-' + stage + '.iso'
                                 for mode in ('desktop', 'headless')
                                 for stage in ('initialize', 'update', 'verify', 'interrupt1',
                                               'interrupt2', 'interrupt3', 'verify-previous',
                                               'files-initialize', 'files-update', 'files-verify',
                                               'state-initialize', 'state-update', 'state-verify'))
        if output.parent != expected_root or output.name not in ('desktop.iso', 'headless.iso') + persistent_names:
            parser.error('Block write images must remain inside their dedicated acceptance directory')
        if output.name in persistent_names:
            if not all(marker in kernel_data for marker in (
                    b'[PERSISTENT-PROBE] INITIAL TRANSACTION FLUSH PASS',
                    b'[PERSISTENT-PROBE] UPDATED TRANSACTION FLUSH PASS',
                    b'[PERSISTENT-PROBE] UPDATED TRANSACTION RECOVERED PASS',
                    b'[PERSISTENT-PROBE] REAL RESET REATTACH RECOVERY PASS')):
                parser.error('Incomplete persistent transaction acceptance fixture')
            if '-persistent-interrupt' in output.name or output.name.endswith('-persistent-verify-previous.iso'):
                if not all(marker in kernel_data for marker in (
                        b'[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER 1',
                        b'[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER 2',
                        b'[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER 3',
                        b'[PERSISTENT-PROBE] INTERRUPTED TRANSACTION PREVIOUS PAYLOAD RECOVERED PASS')):
                    parser.error('Incomplete persistent interruption acceptance fixture')
            if '-persistent-files-' in output.name:
                if not all(marker in kernel_data for marker in (
                        b'[PERSISTENT-FILES] INITIAL FILES COMMITTED PASS',
                        b'[PERSISTENT-FILES] PREVIOUS FILES RECOVERED PASS',
                        b'[PERSISTENT-FILES] UPDATED FILES COMMITTED PASS',
                        b'[PERSISTENT-FILES] UPDATED FILES RECOVERED PASS',
                        b'[PERSISTENT-FILES] REAL RESET REATTACH RECOVERY PASS',
                        b'[PERSISTENT-FILES] WRITE AUTHORIZATION REJECTED PASS')):
                    parser.error('Incomplete persistent file acceptance fixture')
            if '-persistent-state-' in output.name:
                if not all(marker in kernel_data for marker in (
                        b'[PERSISTENT-STATE] INITIAL CONFIG AND BATCH COMMITTED PASS',
                        b'[PERSISTENT-STATE] PREVIOUS CONFIG AND LOG RECOVERED PASS',
                        b'[PERSISTENT-STATE] UPDATED CONFIG AND BATCH COMMITTED PASS',
                        b'[PERSISTENT-STATE] UPDATED CONFIG AND LOG RECOVERED PASS',
                        b'[PERSISTENT-STATE] REAL RESET REATTACH RECOVERY PASS',
                        b'[PERSISTENT-STATE] WRITE AUTHORIZATION REJECTED PASS')):
                    parser.error('Incomplete persistent state acceptance fixture')
        if not all(marker in kernel_data for marker in (
                b'[BLOCK-WRITE-FIXTURE] AUTHORIZED',
                b'[BLOCK-WRITE-FIXTURE] WRITE AND FLUSH PASS')):
            parser.error('Incomplete block write acceptance fixture')
        print('WARNING: disposable block write acceptance image; never distribute or deploy', flush=True)
    is_watchdog_fault = b'[WATCHDOG-FAULT]' in kernel_data
    if is_watchdog_fault and not args.allow_watchdog_fault:
        parser.error('Refusing to package a watchdog fault kernel without explicit acceptance authorization')
    if args.allow_watchdog_fault:
        expected_kernel = Path('build/watchdog-fault/x86_64/kernel.bin').resolve()
        expected_root = Path('build/runtime-acceptance/watchdog-fault').resolve()
        output = args.output.resolve()
        if (not is_watchdog_fault or args.arch != 'x86_64' or
                args.kernel.resolve() != expected_kernel or
                args.ssh_config or args.allow_test_fixture or args.allow_netirq_fault or
                args.allow_virtio_net_irq_loss or args.allow_device_lifecycle or
                args.allow_pci_change or args.allow_msi_probe):
            parser.error('Invalid isolated watchdog fault kernel or conflicting authorization')
        if output.parent != expected_root or output.name not in ('desktop.iso', 'headless.iso'):
            parser.error('Watchdog fault images must remain in their dedicated runtime acceptance directory')
        required = (b'[WATCHDOG-FAULT] WITHHOLD MAIN CONTEXT CHECKPOINT',
                    b'[WATCHDOG-FAULT] REAL PIT STALL DETECTED',
                    b'[WATCHDOG-FAULT] RECOVERY AND COUNTERS PASS')
        if not all(marker in kernel_data for marker in required):
            parser.error('Incomplete watchdog fault fixture')
        print('WARNING: isolated watchdog fault acceptance image; never distribute or deploy', flush=True)
    is_msi_probe = b'[MSI-PROBE]' in kernel_data
    if is_msi_probe and not args.allow_msi_probe:
        parser.error('Refusing to package an MSI probe kernel without explicit acceptance authorization')
    if args.allow_msi_probe:
        expected_kernel = Path('build/msi-probe/x86_64/kernel.bin').resolve()
        if (not is_msi_probe or args.arch != 'x86_64' or args.kernel.resolve() != expected_kernel or
                args.ssh_config or args.allow_test_fixture or args.allow_netirq_fault or
                args.allow_virtio_net_irq_loss or args.allow_device_lifecycle or args.allow_pci_change):
            parser.error('Invalid isolated MSI probe kernel or conflicting authorization')
        required = (
            b'[MSI-PROBE] START',
            b'[MSI-PROBE] PCI MSI ENABLED',
            b'[MSI-PROBE] 32 HARDWARE MESSAGES AND EOI PASS',
            b'[MSI-PROBE] RETIRED VECTOR NO CALLBACK PASS',
        )
        if not all(marker in kernel_data for marker in required):
            parser.error('Missing required MSI probe fixture markers')
        output = args.output.resolve()
        if output.parent != Path('build/runtime-acceptance/msi-probe').resolve() or output.name not in ('desktop.iso', 'headless.iso'):
            parser.error('MSI probe images must remain in their dedicated runtime acceptance directory')
        print('WARNING: isolated MSI hardware acceptance image; never distribute or deploy', flush=True)
    is_pci_change = b'[PCI-CHANGE-FIXTURE]' in kernel_data
    if is_pci_change and not args.allow_pci_change:
        parser.error('Refusing to package a PCI change kernel without explicit acceptance authorization')
    if args.allow_pci_change:
        expected_kernel = Path('build/pci-change/x86_64/kernel.bin').resolve()
        if (not is_pci_change or args.arch != 'x86_64' or args.kernel.resolve() != expected_kernel or
                args.ssh_config or args.allow_test_fixture or args.allow_netirq_fault or
                args.allow_virtio_net_irq_loss or args.allow_device_lifecycle):
            parser.error('Invalid isolated PCI change kernel or conflicting authorization')
        if not all(marker in kernel_data for marker in (
                b'[PCI-CHANGE-FIXTURE] ARMED',
                b'[PCI-CHANGE-FIXTURE] DEVICE DISCOVERY PASS',
                b'[PCI-CHANGE-FIXTURE] ACTIVE REMOVAL ARMED',
                b'[PCI-CHANGE-FIXTURE] ACTIVE BLOCK OFFLINE RESET AND DMA RELEASE PASS',
                b'[PCI-CHANGE-FIXTURE] ACTIVE DEVICE REMOVED OFFLINE ID RETAINED PASS')):
            parser.error('Missing required PCI change fixture markers')
        output = args.output.resolve()
        if output.parent != Path('build/runtime-acceptance/pci-change').resolve() or output.name not in ('desktop.iso', 'headless.iso', 'desktop-storage.iso', 'headless-storage.iso'):
            parser.error('PCI change images must remain in their dedicated runtime acceptance directory')
        storage_image = output.name in ('desktop-storage.iso', 'headless-storage.iso')
        grub_text = args.grub.read_text(encoding='utf-8')
        if storage_image:
            if not all(marker in kernel_data for marker in (
                    b'[PCI-CHANGE-FIXTURE] ACTIVE STORAGE MOUNT AND OPEN FILES PASS',
                    b'[PCI-CHANGE-FIXTURE] STOPPED STORAGE REFERENCES ISOLATED PASS',
                    b'[PCI-CHANGE-FIXTURE] REMOVED STORAGE HANDLES AND MOUNT RECLAIMED PASS')):
                parser.error('Incomplete storage removal acceptance fixture')
            entries = [line.split(';', 1)[0].split() for line in grub_text.splitlines()
                       if 'multiboot2 /boot/kernel.bin' in line and ';' in line]
            if (len(entries) != 2 or any(
                    tokens.count('yuanxiangos.storage_removal=1') != 1 or
                    sum(token.startswith('yuanxiangos.storage_removal') for token in tokens) != 1 or
                    tokens.count('yuanxiangos.runtime_probe=1') != 1 for tokens in entries) or
                    'yuanxiangos.block_probe' in grub_text or 'yuanxiangos.pcifault' in grub_text or
                    'yuanxiangos.block_write' in grub_text):
                parser.error('Storage removal images require explicit isolated authorization in both boot entries')
        elif 'yuanxiangos.storage_removal' in grub_text:
            parser.error('Storage removal authorization requires a dedicated storage removal image')
        print('WARNING: isolated PCI change acceptance image; never distribute or deploy', flush=True)
    lifecycle_normal = (b'[VIRTIO-LIFECYCLE]' in kernel_data or b'[E1000-LIFECYCLE]' in kernel_data)
    lifecycle_fault = (b'[VIRTIO-LIFECYCLE-FAULT]' in kernel_data or b'[E1000-LIFECYCLE-FAULT]' in kernel_data)
    if (lifecycle_normal or lifecycle_fault) and not args.allow_device_lifecycle:
        parser.error('Refusing to package a device lifecycle kernel without explicit acceptance authorization')
    if args.allow_device_lifecycle:
        fault = args.allow_device_lifecycle == 'fault'
        variant = 'virtio-lifecycle-fault' if fault else 'virtio-lifecycle'
        expected_kernel = Path('build/' + variant + '/x86_64/kernel.bin').resolve()
        if (args.arch != 'x86_64' or args.allow_test_fixture or args.allow_netirq_fault or
                args.allow_virtio_net_irq_loss or args.ssh_config or
                args.kernel.resolve() != expected_kernel or
                lifecycle_normal != (not fault) or lifecycle_fault != fault):
            parser.error('Invalid isolated device lifecycle kernel or conflicting authorization')
        required = (
            b'[VIRTIO-LIFECYCLE-FAULT] NET QUARANTINE PASS',
            b'[VIRTIO-LIFECYCLE-FAULT] GPU QUARANTINE PASS',
            b'[E1000-LIFECYCLE-FAULT] QUARANTINE PASS',
            b'[E1000-LIFECYCLE-FAULT] RESET CONFIRMATION WITHHELD',
        ) if fault else (
            b'[VIRTIO-LIFECYCLE] NET THREE CYCLES PASS',
            b'[VIRTIO-LIFECYCLE] GPU THREE CYCLES PASS',
            b'[E1000-LIFECYCLE] THREE CYCLES PASS',
        )
        if not all(marker in kernel_data for marker in required):
            parser.error('Missing required device lifecycle fixture markers')
        output = args.output.resolve()
        expected_root = Path('build/runtime-acceptance/' + variant).resolve()
        if output.parent != expected_root or output.name not in ('desktop.iso', 'headless.iso'):
            parser.error('Device lifecycle images must remain in their dedicated runtime acceptance directory')
        print('WARNING: isolated device lifecycle acceptance image; never distribute or deploy', flush=True)
    is_virtio_irq_loss = b'[VIRTIO-NET-IRQ-FAULT]' in kernel_data
    if is_virtio_irq_loss and not args.allow_virtio_net_irq_loss:
        parser.error('Refusing to package a VirtIO-net IRQ fault kernel without explicit acceptance authorization')
    if args.allow_virtio_net_irq_loss:
        expected_kernel = Path('build/virtio-net-irq-loss/x86_64/kernel.bin').resolve()
        if not is_virtio_irq_loss or args.arch != 'x86_64' or args.allow_test_fixture or args.allow_netirq_fault or args.kernel.resolve() != expected_kernel:
            parser.error('Invalid isolated VirtIO-net IRQ loss kernel')
        if b'[VIRTIO-NET-IRQ-FAULT] RX NOTIFICATION SUPPRESSED' not in kernel_data:
            parser.error('Missing VirtIO-net notification loss fixture')
        output = args.output.resolve()
        if args.ssh_config:
            if output.parent.parent != Path('build/ssh-deployment').resolve() or not output.parent.name.startswith('runtime-virtio-net-irq-loss-'):
                parser.error('VirtIO-net fault SSH images require a disposable runtime-virtio-net-irq-loss directory')
        else:
            expected_roots = (
                Path('build/runtime-acceptance/netirq-intx-pic/fault-virtio-loss').resolve(),
                Path('build/runtime-acceptance/netirq-msix-apic/fault-virtio-loss').resolve(),
            )
            if output.parent not in expected_roots or output.name not in ('desktop.iso', 'headless.iso'):
                parser.error('VirtIO-net fault images must remain in their dedicated runtime acceptance directory')
        print('WARNING: isolated VirtIO-net IRQ loss acceptance image; never distribute or deploy', flush=True)
    is_netirq_fault = b'[NETIRQ-FAULT]' in kernel_data
    if is_netirq_fault and not args.allow_netirq_fault:
        parser.error('Refusing to package a network IRQ fault kernel without explicit acceptance authorization')
    if args.allow_netirq_fault:
        fault = args.allow_netirq_fault
        expected_kernel = Path('build/netirq-fault-' + fault + '/x86_64/kernel.bin').resolve()
        if not is_netirq_fault or args.arch != 'x86_64' or args.allow_test_fixture or args.kernel.resolve() != expected_kernel:
            parser.error('Invalid isolated network IRQ fault kernel')
        if fault == 'loss':
            if b'[NETIRQ-FAULT] RX NOTIFICATION MASKED' not in kernel_data:
                parser.error('Expected RX notification loss fixture')
        elif b'[NETIRQ-FAULT] LEVEL SOURCE ASSERTED' not in kernel_data:
            parser.error('Expected interrupt storm fixture')
        output = args.output.resolve()
        if args.ssh_config:
            if output.parent.parent != Path('build/ssh-deployment').resolve() or not output.parent.name.startswith('runtime-netirq-fault-'):
                parser.error('Fault SSH images require a disposable runtime-netirq-fault directory')
        else:
            expected_root = Path('build/runtime-acceptance/netirq-intx-pic/fault-' + fault).resolve()
            if output.parent != expected_root or output.name not in ('desktop.iso', 'headless.iso'):
                parser.error('Fault images must remain in their dedicated runtime acceptance directory')
        print('WARNING: isolated network IRQ fault acceptance image; never distribute or deploy', flush=True)
    fixture_marker = b'GRAPHOS_TEST_ONLY_SSH_PRIVATE_KEY_V1'
    is_fixture = fixture_marker in args.kernel.read_bytes()
    if is_fixture and not args.allow_test_fixture:
        parser.error('Refusing to package a test kernel containing disposable SSH private key material')
    if args.allow_test_fixture:
        if not is_fixture:
            parser.error('Expected a marked SSH test fixture kernel')
        fixture_root = Path('build/x86_64-lwip-ssh-service-fixture').resolve()
        if fixture_root not in args.output.resolve().parents or fixture_root not in args.kernel.resolve().parents:
            parser.error('SSH test fixture inputs and outputs must remain inside the isolated fixture build directory')
        print('WARNING: disposable SSH test image; do not distribute or deploy', flush=True)
    if not native_elf(args.kernel):
        parser.error(f'Kernel architecture mismatch: {args.kernel}')
    if args.efi_image:
        args.efi_image = args.efi_image.resolve()
        if not args.efi_image.is_file() or not args.efi_image.stat().st_size:
            parser.error('Missing EFI system partition image')
        if args.efi_image.stat().st_size % 512:
            parser.error('EFI image must be aligned to 512-byte sectors')
    names = set()
    for app in args.applications:
        if not re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9_.-]{0,25}\.xap', app.name):
            parser.error(f'Invalid application filename: {app.name}')
        if app.name.lower() in names:
            parser.error(f'Duplicate application: {app.name}')
        names.add(app.name.lower())
        if not app.is_file() or not 0 < app.stat().st_size <= 4 * 1024 * 1024:
            parser.error(f'Invalid application size or missing file: {app}')
        if not native_elf(app):
            parser.error(f'Application architecture mismatch: {app}')
    config = args.grub.read_text(encoding='utf-8')
    # GRUB loads the kernel through conditional commands in both boot paths.
    # Recognize direct and conditional multiboot2 commands, not comments.
    boot_lines = [line for line in config.splitlines()
                  if line.strip().startswith(('multiboot2 ', 'if multiboot2 '))]
    idle_options = tuple(token.rstrip(';') for line in boot_lines
                         for token in line.split() if token.startswith('yuanxiangos.idle_one_shot'))
    if args.allow_idle_one_shot:
        required_idle = ('yuanxiangos.idle_one_shot=1', 'yuanxiangos.irq=apic',
                         'yuanxiangos.clocksource=hpet', 'yuanxiangos.clockevent=calibrate',
                         'yuanxiangos.runtime_probe=1')
        forbidden_idle = ('yuanxiangos.block_', 'yuanxiangos.ap_', 'yuanxiangos.smp_',
                          'yuanxiangos.clockfault', 'yuanxiangos.watchdogfault',
                          'yuanxiangos.pcifault', 'yuanxiangos.storage_removal',
                          'yuanxiangos.persistent_probe', 'yuanxiangos.netirq', 'yuanxiangos.netstopfault')
        if len(boot_lines) != 2:
            parser.error('Runtime idle one-shot requires both boot entries')
        for line in boot_lines:
            tokens = line.split(';', 1)[0].split()
            if (any(tuple(token for token in tokens if token.startswith(option.split('=')[0])) != (option,)
                    for option in required_idle) or
                    any(token.startswith(forbidden_idle) for token in tokens)):
                parser.error('Invalid or conflicting runtime idle one-shot boot authorization')
        print('WARNING: isolated runtime idle one-shot acceptance image; never distribute or deploy', flush=True)
    elif idle_options:
        parser.error('Runtime idle one-shot authorization is forbidden in normal images')
    storage_irq_options = [[token.rstrip(';') for token in line.split()
                            if token.startswith('yuanxiangos.storage_irq')] for line in boot_lines]
    if is_storage_irq:
        if (len(boot_lines) != 2 or any(options != ['yuanxiangos.storage_irq=msix']
                                        for options in storage_irq_options) or
                any([token.rstrip(';') for token in line.split() if token.startswith('yuanxiangos.irq=')]
                    != ['yuanxiangos.irq=apic'] for line in boot_lines)):
            parser.error('Invalid Storage IRQ boot authorization')
    elif any(storage_irq_options):
        parser.error('Storage IRQ authorization is forbidden outside its isolated fixture')
    if args.allow_storage_wait:
        for line in boot_lines:
            tokens = [token.rstrip(';') for token in line.split()]
            block_options = [token for token in tokens if token.startswith('yuanxiangos.block_probe')]
            runtime_options = [token for token in tokens if token.startswith('yuanxiangos.runtime_probe')]
            if (block_options != ['yuanxiangos.block_probe=1'] or
                    runtime_options != ['yuanxiangos.runtime_probe=1'] or
                    any(token.startswith(('yuanxiangos.block_write', 'yuanxiangos.persistent_probe',
                                          'yuanxiangos.ap_startup', 'yuanxiangos.smp_',
                                          'yuanxiangos.pcifault', 'yuanxiangos.storage_removal',
                                          'yuanxiangos.watchdogfault')) for token in tokens)):
                parser.error('Invalid Storage wait boot authorization')
        if len(boot_lines) != 2:
            parser.error('Storage wait requires explicit authorization in both boot entries')
    ap_options = [[token.rstrip(';') for token in line.split()
                   if token.startswith('yuanxiangos.ap_startup')] for line in boot_lines]
    smp_options = [[token.rstrip(';') for token in line.split()
                    if token.startswith('yuanxiangos.smp_acceptance')] for line in boot_lines]
    tlb_timeout_options = [[token.rstrip(';') for token in line.split()
                            if token.startswith('yuanxiangos.smp_tlb_timeout')] for line in boot_lines]
    if args.allow_smp_tlb_timeout:
        if len(boot_lines) != 2 or tlb_timeout_options != [['yuanxiangos.smp_tlb_timeout=1']] * 2:
            parser.error('TLB timeout requires explicit authorization in both boot entries')
    elif any(tlb_timeout_options):
        parser.error('TLB timeout boot authorization is forbidden outside dedicated timeout images')
    if args.allow_smp_sync:
        if len(boot_lines) != 2 or smp_options != [['yuanxiangos.smp_acceptance=1']] * 2:
            parser.error('SMP synchronization requires explicit authorization in both boot entries')
    elif any(smp_options):
        parser.error('SMP boot authorization is forbidden outside isolated SMP images')
    if args.allow_ap_startup:
        required_ap_option = ('yuanxiangos.ap_startup=smp-sync' if args.allow_smp_sync else
                              'yuanxiangos.ap_startup=multi-timeout' if args.allow_ap_multi_timeout else
                              'yuanxiangos.ap_startup=multi-execute' if args.allow_ap_multi_execute else
                              'yuanxiangos.ap_startup=multi-context' if args.allow_ap_multi_context else
                              'yuanxiangos.ap_startup=multi-memory' if args.allow_ap_multi_memory else
                              'yuanxiangos.ap_startup=multi-prepare' if args.allow_ap_multi_prepare else
                              'yuanxiangos.ap_startup=timeout' if args.allow_ap_timeout else
                              'yuanxiangos.ap_startup=execute' if args.allow_ap_execute else
                              'yuanxiangos.ap_startup=fixture')
        if len(boot_lines) != 2 or ap_options != [[required_ap_option]] * 2:
            parser.error('AP startup fixture requires explicit authorization in both boot entries')
        if any(token.startswith(('yuanxiangos.block_write', 'yuanxiangos.persistent_probe',
                                 'yuanxiangos.pcifault', 'yuanxiangos.storage_removal',
                                 'yuanxiangos.watchdogfault', 'yuanxiangos.clockfault',
                                 'yuanxiangos.netstopfault', 'yuanxiangos.netirq',
                                 'yuanxiangos.clockevent', 'yuanxiangos.clocksource'))
               for line in boot_lines for token in line.split()):
            parser.error('Conflicting AP startup boot authorization')
        if any('yuanxiangos.irq=apic' not in line.split(';', 1)[0].split()
               or 'yuanxiangos.runtime_probe=1' not in line.split(';', 1)[0].split()
               for line in boot_lines):
            parser.error('AP startup fixture requires APIC and runtime probe in both boot entries')
    elif any(ap_options):
        parser.error('AP startup authorization is forbidden in normal images')
    watchdog_options = [token.rstrip(';') for line in boot_lines
                        for token in line.split() if token.startswith('yuanxiangos.watchdogfault')]
    if args.allow_watchdog_fault:
        if len(boot_lines) != 2 or watchdog_options != ['yuanxiangos.watchdogfault=stall'] * 2:
            parser.error('Watchdog fixture requires explicit stall authorization in both boot entries')
        for line in boot_lines:
            options = [token.rstrip(';') for token in line.split()
                       if token.startswith('yuanxiangos.watchdogfault')]
            if options != ['yuanxiangos.watchdogfault=stall']:
                parser.error('Invalid or duplicate watchdog boot authorization')
    elif watchdog_options:
        parser.error('Watchdog fault boot authorization is forbidden in normal images')
    block_write_options = [token.rstrip(';') for line in boot_lines
                           for token in line.split() if token.startswith('yuanxiangos.block_write')]
    if args.allow_block_write:
        if len(boot_lines) != 2 or block_write_options != ['yuanxiangos.block_write=fixture'] * 2:
            parser.error('Block write fixture requires explicit authorization in both boot entries')
        for line in boot_lines:
            options = [token.rstrip(';') for token in line.split() if token.startswith('yuanxiangos.block_write')]
            if options != ['yuanxiangos.block_write=fixture']:
                parser.error('Invalid or duplicate block write authorization')
    elif block_write_options:
        parser.error('Block write authorization is forbidden in normal images')
    persistent_options = [token.rstrip(';') for line in boot_lines
                          for token in line.split() if token.startswith('yuanxiangos.persistent_probe')]
    persistent_image = args.allow_block_write and args.output.name in persistent_names
    if persistent_image:
        stage = args.output.stem.split('-persistent-', 1)[1]
        expected = 'yuanxiangos.persistent_probe=' + stage
        if len(boot_lines) != 2 or persistent_options != [expected] * 2:
            parser.error('Persistent transaction fixture requires explicit authorization in both boot entries')
        for line in boot_lines:
            tokens = [token.rstrip(';') for token in line.split()]
            options = [token for token in tokens if token.startswith('yuanxiangos.persistent_probe')]
            if (options != [expected] or tokens.count('yuanxiangos.runtime_probe=1') != 1 or
                    any(token.startswith(('yuanxiangos.block_probe', 'yuanxiangos.partition_probe',
                                          'yuanxiangos.fat32_probe', 'yuanxiangos.storage_removal',
                                          'yuanxiangos.pcifault', 'yuanxiangos.watchdogfault')) for token in tokens)):
                parser.error('Invalid or conflicting persistent transaction authorization')
    elif persistent_options:
        parser.error('Persistent transaction authorization is forbidden outside dedicated acceptance images')
    update_options = [token.rstrip(';') for line in boot_lines
                      for token in line.split() if token.startswith(('yuanxiangos.update_storage', 'yuanxiangos.update_execution'))]
    if args.allow_update_fixture and (is_update_execution or is_update_storage):
        profile = 'execution' if is_update_execution else 'storage'
        stage = args.output.stem.split('-' + profile + '-', 1)[1]
        expected = 'yuanxiangos.update_' + profile + '=' + stage
        if len(boot_lines) != 2 or update_options != [expected] * 2:
            parser.error('Update storage requires exact operation authorization in both boot entries')
        for line in boot_lines:
            tokens = line.split(';', 1)[0].split()
            options = [token for token in tokens if token.startswith(('yuanxiangos.update_storage', 'yuanxiangos.update_execution'))]
            if options != [expected] or any(token.startswith((
                    'yuanxiangos.block_write', 'yuanxiangos.persistent_probe', 'yuanxiangos.block_probe',
                    'yuanxiangos.storage_removal', 'yuanxiangos.serial_management=local')) for token in tokens):
                parser.error('Conflicting update storage boot authorization')
    elif update_options:
        parser.error('Update storage authorization forbidden outside dedicated fixture images')
    # Keep remote management opt-in and private. Templates cannot silently
    # enable it, and public images must never receive the authorization.
    for line in boot_lines:
        tokens = line.split(';', 1)[0].split()
        if any(token == 'yuanxiangos.ssh.management' or token.startswith('yuanxiangos.ssh.management=') for token in tokens):
            parser.error('SSH management must be selected through --ssh-management, not the GRUB template')
    if args.ssh_management is not None:
        lines = config.splitlines(keepends=True)
        modified = 0
        for index, line in enumerate(lines):
            if line.strip().startswith(('multiboot2 ', 'if multiboot2 ')):
                option = ' yuanxiangos.ssh.management=' + args.ssh_management
                if ';' in line:
                    lines[index] = line.replace(';', option + ';', 1)
                else:
                    lines[index] = line.rstrip('\r\n') + option + '\n'
                modified += 1
        if not modified or modified != len(boot_lines):
            parser.error('Cannot apply SSH management authorization to all boot entries')
        config = ''.join(lines)
    begin = '# YUANXIANGOS_MODULES_BEGIN'
    end = '# YUANXIANGOS_MODULES_END'
    if config.count(begin) != 1 or config.count(end) != 1:
        parser.error('Invalid GRUB template markers')
    start = config.index(begin) + len(begin)
    stop = config.index(end)
    if start >= stop:
        parser.error('Invalid GRUB template marker order')
    lines = ['\n                    set app_load_failed=0']
    for app in args.applications:
        lines.extend([
            f'                    if ! {module_command} /boot/apps/{app.name} {app.name}; then',
            '                        set app_load_failed=1',
            f"                        echo 'ERROR: Failed to load {app.name}'",
            '                    fi',
        ])
    if ssh_payload is not None:
        lines.extend([
            ' if ! module2 /boot/private/ssh-config.bin graphos-ssh-config-v1; then',
            ' set app_load_failed=1',
            " echo 'ERROR: Failed to load private SSH configuration'",
            ' fi',
        ])
    lines.extend(['                    if [ "$app_load_failed" = 0 ]; then',
                  '                        boot', '                    fi', '                    '])
    config = config[:start] + '\n'.join(lines) + config[stop:]
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    run('grub-file', multiboot_check, args.kernel)
    with tempfile.TemporaryDirectory(prefix='yuanxiangos-package-', dir=output.parent) as tmp:
        work = Path(tmp)
        stage = work / 'iso'
        boot = stage / 'boot'
        (boot / 'grub').mkdir(parents=True)
        (boot / 'apps').mkdir()
        shutil.copyfile(args.kernel, boot / 'kernel.bin')
        (boot / 'grub/grub.cfg').write_text(config, encoding='utf-8')
        files = {'/boot/kernel.bin': boot / 'kernel.bin',
                 '/boot/grub/grub.cfg': boot / 'grub/grub.cfg'}
        if ssh_payload is not None:
            private_config = boot / 'private' / 'ssh-config.bin'
            private_config.parent.mkdir(mode=0o700, exist_ok=True)
            private_config.write_bytes(ssh_payload)
            private_config.chmod(0o600)
            files['/boot/private/ssh-config.bin'] = private_config
        # Include the upstream license whenever the packaged kernel contains lwIP.
        if b'[LWIP] READY DHCP' in args.kernel.read_bytes():
            license_source = Path(__file__).resolve().parents[2] / 'docs/LWIP_LICENSE.txt'
            license_target = stage / 'licenses' / 'LWIP_LICENSE.txt'
            license_target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(license_source, license_target)
            files['/licenses/LWIP_LICENSE.txt'] = license_target
        if 'sshservice.xap' in names or args.allow_update_fixture:
            for name in ('DROPBEAR_LICENSE.txt', 'LIBTOMCRYPT_LICENSE.txt'):
                source = Path(__file__).resolve().parents[2] / 'docs' / name
                target = stage / 'licenses' / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, target)
                files['/licenses/' + name] = target
        for app in args.applications:
            target = boot / 'apps' / app.name
            shutil.copyfile(app, target)
            files['/boot/apps/' + app.name] = target
        if args.efi_image:
            # Expose removable-media boot programs in the ISO filesystem too.
            # Rufus ISO extraction mode needs these files outside the FAT image.
            efi_source = args.efi_image.parent / 'efi-files' / 'EFI' / 'BOOT'
            efi_target = stage / 'EFI' / 'BOOT'
            efi_target.mkdir(parents=True)
            for name in ('BOOTX64.EFI', 'BOOTIA32.EFI'):
                source = efi_source / name
                if not source.is_file():
                    raise RuntimeError(f'Missing EFI executable: {source}')
                target = efi_target / name
                shutil.copyfile(source, target)
                files['/EFI/BOOT/' + name] = target
            # Make GRUB command autoloading independent of the embedded image prefix.
            for platform in ('x86_64-efi', 'i386-efi'):
                source = args.efi_image.parent / 'root/usr/lib/grub' / platform
                if not (source / 'normal.mod').is_file():
                    raise RuntimeError(f'Missing EFI GRUB modules: {source}')
                # GRUB modules require file contents, not host filesystem metadata.
                # Avoid copying file timestamps and extended attributes across DrvFS.
                destination = boot / 'grub' / platform
                shutil.copytree(source, destination, copy_function=shutil.copyfile)
                for module in source.rglob('*'):
                    if module.is_file():
                        copied = destination / module.relative_to(source)
                        if copied.read_bytes() != module.read_bytes():
                            raise RuntimeError(f'GRUB module copy verification failed: {module}')
        run('grub-script-check', boot / 'grub/grub.cfg')
        image = work / 'yuanxiangos.iso'
        if args.efi_image:
            # Preserve GRUB's BIOS boot code and append a real EFI partition.
            # Both EFI firmware architectures share the same FAT image.
            run('grub-mkrescue', '-o', image, stage,
                '-append_partition', '2', '0xef', args.efi_image,
                '-appended_part_as_gpt',
                '-eltorito-alt-boot',
                '-e', '--interval:appended_partition_2:all::',
                '-no-emul-boot')
        else:
            run('grub-mkrescue', '-o', image, stage)
        verify = work / 'verify'
        verify.mkdir()
        command = ['xorriso', '-osirrox', 'on', '-indev', str(image)]
        for index, path in enumerate(files):
            command.extend(['-extract', path, str(verify / str(index))])
        run(*command)
        for index, (path, original) in enumerate(files.items()):
            if (verify / str(index)).read_bytes() != original.read_bytes():
                raise RuntimeError(f'ISO verification failed: {path}')
        try:
            image.replace(output)
        except PermissionError as error:
            # Preserve the verified image when Windows or a hypervisor locks the destination.
            import uuid
            recovery = output.with_name(output.stem + '.pending-' + uuid.uuid4().hex[:12] + '.iso')
            try:
                image.rename(recovery)
            except OSError as recovery_error:
                raise RuntimeError('Cannot replace the destination ISO or preserve the new image: ' + str(recovery_error)) from error
            print('[ERROR] Destination ISO cannot be replaced: ' + str(output), flush=True)
            print('[INFO] The existing ISO has not been modified.', flush=True)
            print('[INFO] Verified new ISO preserved at: ' + str(recovery), flush=True)
            print('[INFO] Check whether VirtualBox, QEMU or another application is using the destination ISO.', flush=True)
            print('[INFO] Release the file lock before rebuilding or replacing the destination.', flush=True)
            raise SystemExit(1)
    print(f'PASS: {output} verified with {len(args.applications)} applications')
    for app in args.applications:
        print('  ' + app.name)


if __name__ == '__main__':
    main()
