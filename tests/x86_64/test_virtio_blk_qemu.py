"""Test modern VirtIO-blk using only disposable deterministic RAW images."""
import argparse
import hashlib
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance'
SECTOR_BYTES = 512
SECTORS = 8192


def expected_byte(sector, offset):
    return (sector * 17 + (sector >> 8) * 13 + offset * 29 + (offset >> 8) * 7 + 0x5a) & 255


def create_fixture(path):
    with path.open('xb') as output:
        for sector in range(SECTORS):
            output.write(bytes(expected_byte(sector, i) for i in range(SECTOR_BYTES)))
    assert path.stat().st_size == SECTORS * SECTOR_BYTES
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_case(qemu, mode, firmware, readonly, combined=False, expect_apic=False, lapic=False, reset_fault=False, lifecycle=False, lifecycle_fault=False, e1000=False, net_stop_fault=False):
    label = mode + '-blk-' + ('ro' if readonly else 'rw-host')
    label += '-' + (firmware.stem if firmware else 'bios')
    if combined:
        label += '-combined'
    if expect_apic:
        label += '-apic'
    if lapic:
        label += '-lapic-icount'
    if reset_fault:
        label += '-reset-fault'
    if lifecycle:
        label += '-lifecycle'
    if lifecycle_fault:
        label += '-lifecycle-fault'
    if net_stop_fault:
        label += '-net-irq-stop-fault'
    if e1000:
        label += '-e1000'
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    image_dir = WORK / 'virtio-reset-fault' if reset_fault else WORK
    if lifecycle:
        image_dir = WORK / 'virtio-lifecycle'
    if lifecycle_fault:
        image_dir = WORK / 'virtio-lifecycle-fault'
    image = image_dir / (mode + '.iso')
    if not image.is_file():
        raise RuntimeError('Missing acceptance image: ' + str(image))
    with tempfile.TemporaryDirectory(prefix='virtio-blk-', dir=WORK) as directory:
        temporary = Path(directory)
        disk = temporary / 'fixture.raw'
        original_hash = create_fixture(disk)
        command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown', '-nic', 'none',
                   '-drive', 'if=none,id=fixture,format=raw,file=' + str(disk) + ',readonly=' + ('on' if readonly else 'off'),
                   '-device', 'virtio-blk-pci-non-transitional,drive=fixture,logical_block_size=512,physical_block_size=512']
        if lapic:
            command += ['-accel', 'tcg,thread=single', '-icount', 'shift=3,align=off,sleep=off']
        if combined:
            index = command.index('-nic')
            del command[index:index + 2]
            nic = 'e1000' if e1000 else 'virtio-net-pci-non-transitional'
            command += ['-netdev', 'user,id=net0', '-device', nic + ',netdev=net0']
        if mode == 'headless':
            command += ['-vga', 'none']
        elif combined:
            command += ['-vga', 'none', '-device', 'virtio-vga']
        if firmware:
            vars_file = temporary / 'vars.fd'
            shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', vars_file)
            command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(vars_file)]
        required = ['[MEM] READY', '[DEVICE] PCI INVENTORY READY', '[DMA] SELF TEST PASS', '[VIRTQUEUE] SELF TEST PASS',
                    '[VIRTIO-BLK] MODERN PCI READY', '[VIRTIO-BLK] Platform DMA and SplitQueue ACTIVE',
                    ' driver=0x0000000000000004',
                    '[VIRTIO-BLK] Capacity sectors=0x0000000000002000',
                    '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE',
                    '[VIRTIO-BLK] HOST MEDIA READ ONLY' if readonly else '[VIRTIO-BLK] HOST MEDIA WRITABLE',
                    '[BLOCK-PROBE] GEOMETRY PASS', '[BLOCK-PROBE] FIRST LAST AND MULTI SECTOR DATA PASS',
                    '[BLOCK-PROBE] BOUNDS AND BUFFER VALIDATION PASS', '[BLOCK-PROBE] READ ONLY POLICY PASS',
                    '[BLOCK-PROBE] 160 REPEATED REQUESTS PASS',
                    '[BLOCK-PROBE] STABLE IDS AND DMA RECLAMATION PASS', '[BLOCK-PROBE] PASS',
                    '[RUNTIME] READY ' + mode.upper(),
                    '[PCI-INVENTORY-PROBE] THREE READ ONLY RESCANS PASS',
                    '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
        if not reset_fault:
            required.append('[STORAGE-WAIT] 160 ASYNC READS CANCELLATION AND GENERATION PASS')
            if WORK.name in ('storage-wait', 'storage-irq'):
                required.extend((
                    '[STORAGE-WAIT-FIXTURE] INTERNAL DIAGNOSTIC ONLY',
                    '[STORAGE-WAIT] UNAUTHORIZED RAW ACCESS REJECTED PASS',
                    '[STORAGE-WAIT] 32 RING3 BLOCK WAKE COPY CANCEL RECLAIM PASS',
                    '[STORAGE-WAIT-FAULT] COMPLETION TIMEOUT OBSERVED',
                    '[STORAGE-WAIT-FAULT] RING3 TIMEOUT AND DMA RELEASED PASS',
                    '[STORAGE-WAIT-FAULT] FRESH MEDIA GENERATION AND REBIND PASS',
                    '[STORAGE-WAIT-FAULT] RESET CONFIRMATION WITHHELD',
                    '[STORAGE-WAIT-FAULT] RING3 DEVICE FAILURE AND DMA RETAINED PASS',
                    '[STORAGE-WAIT-FAULT] PERMANENT QUARANTINE AND REBIND DENIED PASS',
                ))
        if WORK.name == 'storage-irq':
            required.extend((
                '[STORAGE-IRQ-FIXTURE] MSIX ACTIVE',
                '[STORAGE-IRQ-FIXTURE] HARDWARE COMPLETION AND MISSING IRQ FALLBACK PASS',
                '[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED',
            ))
        if reset_fault:
            required.remove('[BLOCK-PROBE] STABLE IDS AND DMA RECLAMATION PASS')
            required += ['[VIRTIO-RESET-FAULT] RESET CONFIRMATION WITHHELD',
                         '[DEVICE] VirtIO binding quarantined',
                         '[VIRTIO-BLK] DMA resources quarantined',
                         '[VIRTIO-RESET-FAULT] REGISTRY QUARANTINE PASS',
                         '[VIRTIO-RESET-FAULT] DMA RETAINED AND REBIND DENIED PASS']
        if firmware:
            required.append('[BOOT64] Firmware: UEFI IA32' if 'i386-code' in firmware.name else '[BOOT64] Firmware: UEFI x64')
        if mode == 'desktop':
            required.append('[FB] READY')
        else:
            required.append('[BOOT64] Mode: HEADLESS')
        if combined:
            required.append('[LWIP] IPv4 address=')
            if e1000:
                required += ['[E1000] 82540EM READY', '[DEVICE] ACTIVE E1000']
            else:
                required += ['[VIRTIO-NET] MODERN PCI READY', ' driver=0x0000000000000002']
            if mode == 'desktop':
                required += ['[GPU] VirtIO GPU 2D scanout ACTIVE', ' driver=0x0000000000000003']
        if expect_apic:
            required += ['[IRQ] APIC BACKEND ACTIVE', '[IRQ] APIC PIT DELIVERY PASS']
        else:
            required.append('[IRQ] PIC BACKEND SELECTED')
        if lapic:
            required += ['[CLOCK-SOURCE] HPET BACKEND ACTIVE',
                         '[CLOCK-EVENT] LAPIC EXCLUSIVE SCHEDULER SOURCE PASS',
                         '[CLOCK-EVENT] LAPIC 100 HZ ACTIVE']
        if lifecycle:
            required.append('[E1000-LIFECYCLE] THREE CYCLES PASS' if e1000 else '[VIRTIO-LIFECYCLE] NET THREE CYCLES PASS')
            if mode == 'desktop':
                required.append('[VIRTIO-LIFECYCLE] GPU THREE CYCLES PASS')
        if lifecycle_fault:
            required.remove('[LWIP] IPv4 address=')
            if e1000:
                required += ['[E1000-LIFECYCLE-FAULT] RESET CONFIRMATION WITHHELD',
                             '[E1000-LIFECYCLE-FAULT] QUARANTINE PASS',
                             '[E1000] DMA resources quarantined']
            else:
                required += [('[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP CONFIRMATION WITHHELD' if net_stop_fault else '[VIRTIO-LIFECYCLE-FAULT] NET RESET CONFIRMATION WITHHELD'),
                             '[VIRTIO-LIFECYCLE-FAULT] NET QUARANTINE PASS',
                             '[VIRTIO-NET] DMA resources quarantined']
            if mode == 'desktop':
                required.remove('[GPU] VirtIO GPU 2D scanout ACTIVE')
                required += ['[VIRTIO-LIFECYCLE-FAULT] GPU RESET CONFIRMATION WITHHELD',
                             '[VIRTIO-LIFECYCLE-FAULT] GPU QUARANTINE PASS',
                             '[GPU] Active backend: software']
        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 90
                while time.monotonic() < deadline:
                    text = serial.read_text(errors='replace')
                    for marker in ('[BLOCK-PROBE] FAIL', 'SELF TEST FAILED', '[VIRTIO-BLK] Request transport failed', '[CPU] EXCEPTION FAILED'):
                        assert marker not in text, (label, marker, str(serial))
                    if all(marker in text for marker in required):
                        break
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited early: ' + label)
                    time.sleep(0.2)
                else:
                    raise RuntimeError(label + ' missing: ' + repr([m for m in required if m not in text]) + '; log=' + str(serial))
                if mode == 'headless':
                    assert '[FB] READY' not in text
                assert process.poll() is None
                for marker in ('[IRQ] APIC ROLLBACK FAILED', '[IRQ] APIC SOURCE ENABLE FAILED', '[IRQ] APIC PIT DELIVERY FAILED', '[IRQ] APIC ROUTE UPDATE FAILED', '[IRQ] APIC ISR READ FAILED', '[IRQ] UNEXPECTED APIC VECTOR', '[IRQ] PIC MASK LOST'):
                    assert marker not in text, marker
                if expect_apic:
                    assert '[IRQ] APIC CONFIGURATION REJECTED' not in text
                    assert '[IRQ] APIC PREREQUISITES REJECTED' not in text
                else:
                    assert '[IRQ] APIC BACKEND ACTIVE' not in text
                if lapic:
                    for marker in ('[CLOCK-EVENT] LAPIC WATCHDOG STALL',
                                   '[CLOCK-EVENT] LAPIC ACTIVATION REJECTED',
                                   '[APIC-TIMER] PIT CLOCK EVENT RETAINED',
                                   '[CLOCK-SOURCE] HPET RUNTIME FAILURE'):
                        assert marker not in text, marker
                assert '[DEVICE] VirtIO BAR claim rejected' not in text
                if reset_fault:
                    assert text.count('[DEVICE] VirtIO binding quarantined') == 1
                    assert text.count('[VIRTIO-BLK] DMA resources quarantined') == 1
                    assert text.count('[VIRTIO-RESET-FAULT] RESET CONFIRMATION WITHHELD') == 1
                elif WORK.name in ('storage-wait', 'storage-irq'):
                    assert text.count('[DEVICE] VirtIO binding quarantined') == 1
                    assert text.count('[VIRTIO-BLK] DMA resources quarantined') == 1
                    assert text.count('[STORAGE-WAIT-FAULT] COMPLETION TIMEOUT OBSERVED') == 2
                    assert text.count('[STORAGE-WAIT-FAULT] RESET CONFIRMATION WITHHELD') == 1
                    sequence = (
                        '[STORAGE-WAIT-FAULT] RING3 TIMEOUT AND DMA RELEASED PASS',
                        '[STORAGE-WAIT-FAULT] FRESH MEDIA GENERATION AND REBIND PASS',
                        '[STORAGE-WAIT-FAULT] RESET CONFIRMATION WITHHELD',
                        '[VIRTIO-BLK] DMA resources quarantined',
                        '[STORAGE-WAIT-FAULT] RING3 DEVICE FAILURE AND DMA RETAINED PASS',
                        '[STORAGE-WAIT-FAULT] PERMANENT QUARANTINE AND REBIND DENIED PASS',
                        '[BLOCK-PROBE] PASS',
                    )
                    positions = [text.index(marker) for marker in sequence]
                    assert positions == sorted(set(positions)), positions
                    assert '[VIRTIO-BLK] ORIGINAL DEVICE ID REATTACHED' not in text[positions[2]:]
                    assert '[VIRTIO-RESET-FAULT]' not in text
                elif lifecycle_fault:
                    assert text.count('[DEVICE] VirtIO binding quarantined') == (int(mode == 'desktop') + int(not e1000))
                    assert '[VIRTIO-BLK] DMA resources quarantined' not in text
                    assert '[VIRTIO-RESET-FAULT]' not in text
                else:
                    assert '[DEVICE] VirtIO binding quarantined' not in text
                    assert '[VIRTIO-RESET-FAULT]' not in text
                import re
                if WORK.name == 'storage-irq':
                    counters = {}
                    for name in ('events', 'verified', 'polling'):
                        values = re.findall(r'\[STORAGE-IRQ-FIXTURE\] ' + name + r'=(0x[0-9a-f]+)', text)
                        assert len(values) == 1, (label, name, values)
                        counters[name] = int(values[0], 16)
                    assert counters['events'] == counters['verified'] == 159, counters
                    assert counters['polling'] == 1, counters
                    assert text.count('[STORAGE-IRQ-FIXTURE] MSIX ACTIVE') == 5
                    assert text.count('[STORAGE-IRQ-FIXTURE] HARDWARE COMPLETION AND MISSING IRQ FALLBACK PASS') == 1
                    assert '[STORAGE-IRQ-FIXTURE] IRQ TEARDOWN UNCONFIRMED' not in text
                    assert '[STORAGE-IRQ-FIXTURE] MSIX SETUP REJECTED' not in text
                    print('[PASS] Storage MSI-X counters:', counters, flush=True)
                bindings = re.findall(r'\[DEVICE\] ACTIVE VirtIO id=(0x[0-9a-f]+) driver=(0x[0-9a-f]+)', text)
                expected = {4}
                if combined:
                    if not e1000:
                        expected.add(2)
                    if mode == 'desktop':
                        expected.add(3)
                actual = [(int(device, 16), int(driver, 16)) for device, driver in bindings]
                block_bindings = [device for device, driver in actual if driver == 4]
                expected_block_bindings = 1 if reset_fault else (5 if WORK.name in ('storage-wait', 'storage-irq') else 4)
                assert len(block_bindings) == expected_block_bindings, actual
                assert len(set(block_bindings)) == 1, actual
                lifecycle_cycles = 3 * (int(mode == 'desktop') + int(not e1000)) if lifecycle else 0
                assert len(actual) == len(expected) + expected_block_bindings - 1 + lifecycle_cycles, actual
                for driver in expected:
                    ids = [device for device, kind in actual if kind == driver]
                    assert len(set(ids)) == 1, actual
                    expected_count = expected_block_bindings if driver == 4 else (4 if lifecycle else 1)
                    assert len(ids) == expected_count, actual
                if lifecycle:
                    net_pass = '[E1000-LIFECYCLE] THREE CYCLES PASS' if e1000 else '[VIRTIO-LIFECYCLE] NET THREE CYCLES PASS'
                    assert text.count(net_pass) == 1
                    if e1000:
                        assert text.count('[DEVICE] ACTIVE E1000') == 4
                        assert text.count('[E1000] STOPPED AND DMA RELEASED') == 3
                        assert '[E1000] DMA resources quarantined' not in text
                        assert '[E1000-LIFECYCLE] FAIL' not in text
                    assert text.count('[VIRTIO-LIFECYCLE] GPU THREE CYCLES PASS') == (1 if mode == 'desktop' else 0)
                    assert '[VIRTIO-LIFECYCLE] NET FAIL' not in text
                    assert '[VIRTIO-LIFECYCLE] GPU FAIL' not in text
                    assert text.count('[VIRTIO-NET] STOPPED AND DMA RELEASED') == (0 if e1000 else 3)
                    assert text.index(net_pass) < text.index('[LWIP] IPv4 address=')
                    if mode == 'desktop':
                        assert text.index('[VIRTIO-LIFECYCLE] GPU THREE CYCLES PASS') < text.index('[GPU] VirtIO GPU 2D scanout ACTIVE')
                else:
                    assert '[VIRTIO-LIFECYCLE]' not in text
                assert {driver for _, driver in actual} == expected, actual
                assert len({device for device, _ in actual}) == len(expected), actual
                if lifecycle_fault:
                    assert '[LWIP] IPv4 address=' not in text
                    assert '[GPU] VirtIO GPU 2D scanout ACTIVE' not in text
                    assert '[VIRTIO-LIFECYCLE-FAULT] NET FAIL' not in text
                    assert '[VIRTIO-LIFECYCLE-FAULT] GPU FAIL' not in text
                    prefix = '[E1000-LIFECYCLE-FAULT] ' if e1000 else '[VIRTIO-LIFECYCLE-FAULT] NET '
                    withheld = prefix + ('IRQ STOP CONFIRMATION WITHHELD' if net_stop_fault else 'RESET CONFIRMATION WITHHELD')
                    if net_stop_fault:
                        assert text.count('[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP DMA RETAINED PASS') == 1
                        assert '[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP FAIL' not in text
                        assert '[VIRTIO-LIFECYCLE-FAULT] NET RESET CONFIRMATION WITHHELD' not in text
                        assert '[VIRTIO-NET] STOPPED AND DMA RELEASED' not in text
                        assert '[VIRTIO-NET] FAILED AND DMA RELEASED' not in text
                        assert text.index(withheld) < text.index('[VIRTIO-NET] DMA resources quarantined') < text.index('[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP DMA RETAINED PASS')
                    isolated = prefix + 'QUARANTINE PASS'
                    assert text.count(withheld) == 1
                    assert text.count(isolated) == 1
                    assert text.index(withheld) < text.index(isolated)
                    if e1000:
                        assert text.count('[DEVICE] ACTIVE E1000') == 1
                        assert text.count('[E1000] DMA resources quarantined') == 1
                        assert '[E1000] STOPPED AND DMA RELEASED' not in text
                        assert '[E1000-LIFECYCLE-FAULT] FAIL' not in text
                        assert '[VIRTIO-NET] MODERN PCI READY' not in text
                        assert text.index(withheld) < text.index('[E1000] DMA resources quarantined') < text.index(isolated)
                    gpu_count = 1 if mode == 'desktop' else 0
                    assert text.count('[VIRTIO-LIFECYCLE-FAULT] GPU RESET CONFIRMATION WITHHELD') == gpu_count
                    assert text.count('[VIRTIO-LIFECYCLE-FAULT] GPU QUARANTINE PASS') == gpu_count
                    if mode == 'desktop':
                        assert text.index('[VIRTIO-LIFECYCLE-FAULT] GPU RESET CONFIRMATION WITHHELD') < text.index('[VIRTIO-LIFECYCLE-FAULT] GPU QUARANTINE PASS') < text.index('[GPU] Active backend: software')
                else:
                    assert '[VIRTIO-LIFECYCLE-FAULT]' not in text
                expected_cycles = 0 if reset_fault else 3
                assert text.count('[BLOCK-PROBE] STOP REBIND CYCLE PASS') == expected_cycles
                assert text.count('[VIRTIO-BLK] STOPPED AND DMA RELEASED') == expected_cycles
                assert text.count('[VIRTIO-BLK] ORIGINAL DEVICE ID REATTACHED') == expected_block_bindings - 1
                if reset_fault:
                    assert '[BLOCK-PROBE] STABLE IDS AND DMA RECLAMATION PASS' not in text
                    injected = text.index('[VIRTIO-RESET-FAULT] RESET CONFIRMATION WITHHELD')
                    quarantine = text.index('[DEVICE] VirtIO binding quarantined')
                    registry = text.index('[VIRTIO-RESET-FAULT] REGISTRY QUARANTINE PASS')
                    retained = text.index('[VIRTIO-RESET-FAULT] DMA RETAINED AND REBIND DENIED PASS')
                    completed = text.index('[BLOCK-PROBE] PASS')
                    assert injected < quarantine < registry < retained < completed
            finally:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
        # Verify the entire image after QEMU has stopped and closed its handles.
        assert disk.stat().st_size == SECTORS * SECTOR_BYTES
        assert hashlib.sha256(disk.read_bytes()).hexdigest() == original_hash, 'Unexpected disk modification'
        print('[PASS]', label, 'data verified, bounds rejected, RAW SHA256 unchanged', flush=True)


def main():
    global WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--work-dir', type=Path, default=WORK,
                        help='Independent acceptance image and log directory')
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--media', choices=('readonly', 'writable', 'both'), default='both')
    parser.add_argument('--combined', action='store_true', help='Require VirtIO block and net together, plus VirtIO GPU in desktop mode')
    parser.add_argument('--expect-apic', action='store_true', help='Require actual APIC delivery from the acceptance image')
    parser.add_argument('--lapic', action='store_true', help='Require LAPIC scheduling in deterministic QEMU')
    parser.add_argument('--reset-fault', action='store_true', help='Require reset confirmation failure and permanent DMA quarantine')
    parser.add_argument('--lifecycle', action='store_true', help='Require network and GPU stop/reinitialize acceptance cycles')
    parser.add_argument('--lifecycle-fault', action='store_true', help='Require network/GPU quarantine without upper-layer attachment')
    parser.add_argument('--e1000', action='store_true', help='Use E1000 instead of VirtIO-net in combined lifecycle acceptance')
    parser.add_argument('--net-stop-fault', action='store_true', help='Require network IRQ teardown confirmation loss')
    args = parser.parse_args()
    if args.net_stop_fault and (not args.lifecycle_fault or args.e1000):
        parser.error('--net-stop-fault requires VirtIO network lifecycle fault acceptance')
    if args.e1000 and (not args.combined or not (args.lifecycle or args.lifecycle_fault)):
        parser.error('--e1000 requires --combined and a lifecycle fixture')
    if args.lifecycle_fault and (not args.combined or args.reset_fault or args.lifecycle):
        parser.error('--lifecycle-fault requires --combined and excludes other lifecycle fixtures')
    if args.lifecycle and (not args.combined or args.reset_fault):
        parser.error('--lifecycle requires --combined and excludes --reset-fault')
    if args.lapic and (not args.expect_apic or not args.firmware):
        parser.error('--lapic requires --expect-apic and UEFI firmware')
    if args.expect_apic and not args.firmware:
        parser.error('--expect-apic requires UEFI firmware for this test')
    WORK = args.work_dir.resolve()
    WORK.mkdir(parents=True, exist_ok=True)
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    media = (True, False) if args.media == 'both' else (args.media == 'readonly',)
    for mode in modes:
        for readonly in media:
            run_case(args.qemu, mode, args.firmware.resolve() if args.firmware else None, readonly, args.combined, args.expect_apic, args.lapic, args.reset_fault, args.lifecycle, args.lifecycle_fault, args.e1000, args.net_stop_fault)


if __name__ == '__main__':
    main()
