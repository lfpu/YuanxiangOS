"""Verify orderly removal of a boot-bound VirtIO block device on Q35."""
import argparse
import hashlib
import json
import socket
import subprocess
import tempfile
import time
from test_pci_change_qemu import WORK, Qmp, wait_marker, free_port
from test_virtio_blk_qemu import create_fixture
from test_fat32_qemu import create_fixture as create_fat32_fixture


def run_case(qemu, mode, fault=None, storage=False):
    assert not (fault and storage)
    image = WORK / (mode + ('-storage' if storage else '') + '.iso')
    assert image.is_file(), image
    label = mode + '-pcie-active-removal'
    if fault:
        label += '-' + fault
    if storage:
        label += '-storage'
    config = (WORK / (mode + ('-storage' if storage else '') + '.cfg')).read_text(encoding='utf-8')
    if storage:
        assert config.count('yuanxiangos.storage_removal=1') == 2
        assert 'yuanxiangos.block_probe=' not in config
    else:
        assert 'yuanxiangos.storage_removal=' not in config
    if fault:
        assert config.count('yuanxiangos.pcifault=' + fault) == 2
    else:
        assert 'yuanxiangos.pcifault=' not in config
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    with tempfile.TemporaryDirectory(prefix='active-removal-', dir=WORK) as directory:
        from pathlib import Path
        disk = Path(directory) / 'fixture.raw'
        original_hash = create_fat32_fixture(disk, 'valid') if storage else create_fixture(disk)
        initial_bindings = 1 if storage else 4
        initial_stops = initial_bindings - 1
        port = free_port()
        command = [qemu, '-machine', 'q35', '-cpu', 'max', '-m', '512', '-smp', '1',
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-nic', 'none',
                   '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off',
                   '-global', 'ICH9-LPC.acpi-pci-hotplug-with-bridge-support=off',
                   '-device', 'pcie-root-port,id=hotplug-port,bus=pcie.0,addr=0x10,chassis=1,slot=1,hotplug=on,power_controller_present=on',
                   '-drive', 'if=none,id=fixture,format=raw,file=' + str(disk) + ',readonly=on',
                   '-device', 'virtio-blk-pci-non-transitional,drive=fixture,id=active-blk,bus=hotplug-port,addr=0x0']
        if mode == 'headless':
            command += ['-vga', 'none']
        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                connection = None
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline:
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited before QMP connection')
                    try:
                        connection = socket.create_connection(('127.0.0.1', port), timeout=2)
                        break
                    except OSError:
                        time.sleep(0.2)
                if connection is None:
                    raise RuntimeError('QMP connection timeout')
                with connection:
                    connection.settimeout(15)
                    qmp = Qmp(connection)
                    try:
                        prefix = '[PCI-CHANGE-FIXTURE] '
                        armed = prefix + 'ACTIVE REMOVAL ARMED'
                        stopped = prefix + 'ACTIVE BLOCK OFFLINE RESET AND DMA RELEASE PASS'
                        power_off = prefix + 'ACTIVE SLOT POWER OFF REQUESTED'
                        completed = prefix + 'ACTIVE DEVICE REMOVED OFFLINE ID RETAINED PASS'
                        before = wait_marker(serial, armed, process)
                        if storage:
                            assert prefix + 'ACTIVE STORAGE MOUNT AND OPEN FILES PASS' in before
                            assert '[BLOCK-PROBE] START' not in before
                        else:
                            assert '[BLOCK-PROBE] PASS' in before
                            assert '[BLOCK-PROBE] STABLE IDS AND DMA RECLAMATION PASS' in before
                        assert '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP' in before
                        assert before.count('[VIRTIO-BLK] MODERN PCI READY') == initial_bindings
                        assert before.count('[VIRTIO-BLK] STOPPED AND DMA RELEASED') == initial_stops
                        assert stopped not in before and power_off not in before
                        topology = qmp.execute('query-pci')
                        assert 'active-blk' in json.dumps(topology), topology
                        (WORK / (label + '-before.json')).write_text(json.dumps(topology, indent=2), encoding='utf-8')
                        qmp.execute('device_del', {'id': 'active-blk'})
                        if fault:
                            expected = (prefix + 'RESET UNCONFIRMED DMA RETAINED POWER OFF DENIED PASS' if fault == 'reset' else prefix + fault.upper() + ' IDENTITY DMA RETAINED REBIND DENIED PASS')
                            text = wait_marker(serial, expected, process, timeout=15)
                            assert text.count(expected) == 1
                            assert text.index(armed) < text.index(prefix + 'ACTIVE REMOVAL REQUEST VALIDATED') < text.index(expected)
                            assert stopped not in text and power_off not in text and completed not in text
                            assert text.count('[VIRTIO-BLK] STOPPED AND DMA RELEASED') == 3
                            assert text.count('[VIRTIO-BLK] MODERN PCI READY') == 4
                            assert text.count('[DEVICE] VirtIO binding quarantined') == 1
                            if fault == 'reset':
                                assert text.count(prefix + 'ACTIVE RESET CONFIRMATION WITHHELD') == 1
                                assert text.count('[VIRTIO-BLK] DMA resources quarantined') == 1
                            else:
                                assert text.count(prefix + 'SYNTHETIC ' + fault.upper() + ' IDENTITY OBSERVATION') == 1
                                assert text.count('[VIRTIO-BLK] DEVICE IDENTITY LOST; DMA RETAINED') == 1
                            if fault != 'reset':
                                maintenance = prefix + 'RUNTIME PRESENCE MAINTENANCE ISOLATION PASS'
                                text = wait_marker(serial, maintenance, process, timeout=5)
                                assert text.count(maintenance) == 1
                                assert text.index(expected) < text.index(maintenance)
                            time.sleep(2)
                            text = wait_marker(serial, expected, process)
                            assert power_off not in text and completed not in text
                            topology = qmp.execute('query-pci')
                            assert 'active-blk' in json.dumps(topology), topology
                            assert 'hotplug-port' in json.dumps(topology), topology
                            (WORK / (label + '-retained.json')).write_text(json.dumps(topology, indent=2), encoding='utf-8')
                            assert process.poll() is None
                        else:
                            text = wait_marker(serial, completed, process, timeout=15)
                            sequence = [prefix + 'ACTIVE BLOCK DATA AND TOPOLOGY PASS', armed,
                                    prefix + 'ACTIVE REMOVAL REQUEST VALIDATED', stopped, power_off, completed]
                            assert all(text.count(marker) == 1 for marker in sequence)
                            positions = [text.index(marker) for marker in sequence]
                            assert positions == sorted(positions), positions
                            assert text.count('[VIRTIO-BLK] STOPPED AND DMA RELEASED') == initial_stops + 1
                            assert text.count('[VIRTIO-BLK] MODERN PCI READY') == initial_bindings
                            if storage:
                                mounted = prefix + 'ACTIVE STORAGE MOUNT AND OPEN FILES PASS'
                                isolated = prefix + 'STOPPED STORAGE REFERENCES ISOLATED PASS'
                                reclaimed = prefix + 'REMOVED STORAGE HANDLES AND MOUNT RECLAIMED PASS'
                                assert all(text.count(marker) == 1 for marker in (mounted, isolated, reclaimed))
                                assert text.index(mounted) < text.index(armed) < text.index(isolated)
                                assert text.index(isolated) < text.index(power_off) < text.index(reclaimed) < text.index(completed)
                                assert '[FILE-DESCRIPTOR] PROCESS REAP PASS' in text
                                assert prefix + 'UNSAFE STORAGE MOUNT RETAINED' not in text
                            assert prefix + 'FAIL' not in text
                            assert '[VIRTIO-BLK] DMA resources quarantined' not in text
                            assert '[VIRTIO-BLK] DEVICE IDENTITY LOST' not in text
                            topology = qmp.execute('query-pci')
                            assert 'active-blk' not in json.dumps(topology), topology
                            assert 'hotplug-port' in json.dumps(topology), topology
                            (WORK / (label + '-after.json')).write_text(json.dumps(topology, indent=2), encoding='utf-8')
                            assert process.poll() is None
                    finally:
                        qmp.close()
            finally:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
        assert hashlib.sha256(disk.read_bytes()).hexdigest() == original_hash
    if fault:
        print('[PASS]', label, 'simulated fault, DMA retained, slot powered, rebind denied, RAW SHA256 unchanged', flush=True)
    else:
        print('[PASS]', label, 'real active block stop, DMA release, PCIe removal, offline stable ID, RAW SHA256 unchanged', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    scenarios = parser.add_mutually_exclusive_group()
    scenarios.add_argument('--fault', choices=('reset', 'missing', 'changed'))
    scenarios.add_argument('--storage', action='store_true', help='Verify active FAT32 mounts and open handles across real PCIe removal')
    args = parser.parse_args()
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        run_case(args.qemu, mode, args.fault, args.storage)


if __name__ == '__main__':
    main()
