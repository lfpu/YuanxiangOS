"""Verify PCI discovery events using disposable QEMU guests and read-only RAW media."""
import argparse
import hashlib
import json
import socket
import subprocess
import tempfile
import time
from pathlib import Path
from test_virtio_blk_qemu import create_fixture

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/pci-change'


class Qmp:
    def __init__(self, connection):
        self.connection = connection
        self.stream = connection.makefile('rb')
        self.sequence = 0
        assert 'QMP' in self.receive()
        self.execute('qmp_capabilities')

    def receive(self):
        line = self.stream.readline()
        if not line:
            raise RuntimeError('QMP connection closed')
        return json.loads(line)

    def execute(self, command, arguments=None):
        self.sequence += 1
        request = {'execute': command, 'id': self.sequence}
        if arguments is not None:
            request['arguments'] = arguments
        self.connection.sendall((json.dumps(request) + '\r\n').encode())
        for _ in range(1000):
            reply = self.receive()
            if reply.get('id') != self.sequence:
                continue
            if 'error' in reply:
                raise RuntimeError(str(reply['error']))
            return reply.get('return')
        raise RuntimeError('QMP response limit exceeded')

    def close(self):
        self.stream.close()


def wait_marker(serial, marker, process, timeout=45):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        text = serial.read_text(errors='replace')
        for failure in ('[PCI-CHANGE-FIXTURE] FAIL', '[PCI-INVENTORY-PROBE] FAIL',
                        '[BLOCK-PROBE] FAIL', '[RUNTIME-PROBE] FAIL', '[CPU] EXCEPTION FAILED'):
            assert failure not in text, (failure, str(serial))
        if marker in text:
            return text
        if process.poll() is not None:
            raise RuntimeError('QEMU exited early: ' + str(serial))
        time.sleep(0.1)
    raise RuntimeError('Missing marker: ' + marker + '; log=' + str(serial))


def free_port():
    with socket.socket() as listener:
        listener.bind(('127.0.0.1', 0))
        return listener.getsockname()[1]


def run_case(qemu, mode, native_pcie=False, discovery_only=False):
    image = WORK / (mode + '.iso')
    assert image.is_file(), image
    label = mode + ('-pcie-native' if native_pcie else '-discovery')
    if discovery_only:
        label += '-readonly'
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    with tempfile.TemporaryDirectory(prefix='qmp-discovery-', dir=WORK) as directory:
        work = Path(directory)
        original = work / 'original.raw'
        added = work / 'added.raw'
        replacement = work / 'replacement.raw'
        # Legacy QEMU drive backends may be automatically deleted when their
        # frontend device is unplugged. Reserve an independent read-only
        # backend for the replacement endpoint and verify all three images.
        hashes = {original: create_fixture(original),
                  added: create_fixture(added),
                  replacement: create_fixture(replacement)}
        port = free_port()
        command = [qemu, '-machine', 'q35' if native_pcie else 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-nic', 'none',
                   '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off',
                   '-drive', 'if=none,id=original,format=raw,file=' + str(original) + ',readonly=on',
                   '-device', 'virtio-blk-pci-non-transitional,drive=original,id=original-blk',
                   '-drive', 'if=none,id=added,format=raw,file=' + str(added) + ',readonly=on',
                   '-drive', 'if=none,id=replacement,format=raw,file=' + str(replacement) + ',readonly=on']
        if native_pcie:
            # Explicit native PCIe topology for this disposable guest only.
            command += ['-global', 'ICH9-LPC.acpi-pci-hotplug-with-bridge-support=off',
                        '-device', 'pcie-root-port,id=hotplug-port,bus=pcie.0,addr=0x10,chassis=1,slot=1,hotplug=on,power_controller_present=on']
        if mode == 'headless':
            command += ['-vga', 'none']
        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 15
                connection = None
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
                        armed = '[PCI-CHANGE-FIXTURE] ARMED'
                        before = wait_marker(serial, armed, process)
                        assert '[BLOCK-PROBE] PASS' in before
                        assert '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP' in before
                        assert '[PCI-CHANGE-FIXTURE] DEVICE DISCOVERY PASS' not in before
                        qmp.execute('device_add', {'driver': 'virtio-blk-pci-non-transitional',
                                                   'drive': 'added', 'id': 'added-blk',
                                                   'bus': 'hotplug-port' if native_pcie else 'pci.0',
                                                   'addr': '0x0' if native_pcie else '0x10'})
                        discovery = '[PCI-CHANGE-FIXTURE] DEVICE DISCOVERY PASS'
                        stable = '[PCI-CHANGE-FIXTURE] STABLE ID NO DUPLICATE EVENT PASS'
                        if native_pcie:
                            topology = qmp.execute('query-pci')
                            (WORK / (label + '-after-add.json')).write_text(
                                json.dumps(topology, indent=2), encoding='utf-8')
                            print('[DIAGNOSTIC] PCI topology after device addition:',
                                  json.dumps(topology), flush=True)
                        try:
                            wait_marker(serial, discovery, process)
                            text = wait_marker(serial, stable, process)
                        except RuntimeError:
                            topology = qmp.execute('query-pci')
                            (WORK / (label + '-discovery-timeout.json')).write_text(
                                json.dumps(topology, indent=2), encoding='utf-8')
                            print('[DIAGNOSTIC] PCI topology at discovery timeout:',
                                  json.dumps(topology), flush=True)
                            raise
                        assert text.count(armed) == text.count(discovery) == text.count(stable) == 1
                        assert text.index(armed) < text.index(discovery) < text.index(stable)
                        if native_pcie:
                            topology = qmp.execute('query-pci')
                            (WORK / (label + '-topology.json')).write_text(
                                json.dumps(topology, indent=2), encoding='utf-8')
                        if discovery_only:
                            if native_pcie:
                                root_ports = [line for line in text.splitlines()
                                              if '[PCI-CHANGE-FIXTURE] ROOT PORT bus=' in line]
                                added_devices = [line for line in text.splitlines()
                                                 if '[PCI-CHANGE-FIXTURE] ADDED DEVICE bus=' in line]
                                assert len(root_ports) >= 2, root_ports
                                native_sequence = [
                                    '[PCI-CHANGE-FIXTURE] EMPTY NATIVE TEST SLOT VALIDATED',
                                    armed,
                                    '[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER ON REQUESTED',
                                    '[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER AND CONFIG ACCESS PASS',
                                    discovery, stable,
                                ]
                                position = -1
                                for marker in native_sequence:
                                    assert text.count(marker) == 1, marker
                                    current = text.index(marker)
                                    assert current > position, marker
                                    position = current
                                assert len(added_devices) == 1, added_devices
                                print('\n'.join(root_ports + added_devices), flush=True)
                            assert '[PCI-CHANGE-FIXTURE] ACTUAL DEVICE REMOVAL OBSERVED PASS' not in text
                        else:
                            if native_pcie:
                                assert '[PCI-CHANGE-FIXTURE] INSERTION EVENTS ACKNOWLEDGED; REMOVAL ARMED' in text
                                assert '[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER OFF REQUESTED' not in text
                            qmp.execute('device_del', {'id': 'added-blk'})
                            removed = '[PCI-CHANGE-FIXTURE] ACTUAL DEVICE REMOVAL OBSERVED PASS'
                            try:
                                text = wait_marker(serial, removed, process, timeout=15)
                            except RuntimeError:
                                # QMP acceptance is not physical removal completion.
                                topology = qmp.execute('query-pci')
                                (WORK / (label + '-removal-timeout.json')).write_text(
                                    json.dumps(topology, indent=2), encoding='utf-8')
                                print('[DIAGNOSTIC] PCI topology after removal request:',
                                      json.dumps(topology), flush=True)
                                raise
                            assert text.count(removed) == 1
                            assert text.index(stable) < text.index(removed)
                            if native_pcie:
                                markers = [stable,
                                           '[PCI-CHANGE-FIXTURE] NATIVE REMOVAL REQUEST AND UNBOUND ENDPOINT VALIDATED',
                                           '[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER OFF REQUESTED', removed]
                                assert all(text.count(marker) == 1 for marker in markers)
                                assert [text.index(marker) for marker in markers] == sorted(text.index(marker) for marker in markers)
                                topology = qmp.execute('query-pci')
                                assert 'added-blk' not in json.dumps(topology), topology
                                assert 'original-blk' in json.dumps(topology), topology
                            qmp.execute('device_add', {'driver': 'virtio-blk-pci-non-transitional',
                                                       'drive': 'replacement', 'id': 'replacement-blk',
                                                       'bus': 'hotplug-port' if native_pcie else 'pci.0',
                                                       'addr': '0x0' if native_pcie else '0x10'})
                            rejected = '[PCI-CHANGE-FIXTURE] RETIRED BDF REUSE REJECTED PASS'
                            text = wait_marker(serial, rejected, process, timeout=15)
                            assert text.count(rejected) == 1
                            assert text.index(removed) < text.index(rejected)
                            if native_pcie:
                                repowered = '[PCI-CHANGE-FIXTURE] RETIRED SLOT REINSERTION POWER ON'
                                assert text.count(repowered) == 1
                                assert text.index(removed) < text.index(repowered) < text.index(rejected)
                            assert text.count(discovery) == 1
                        assert text.count('[VIRTIO-BLK] MODERN PCI READY') == 4
                        assert '[VIRTIO-BLK] DEVICE IDENTITY LOST' not in text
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
        for path, expected in hashes.items():
            assert hashlib.sha256(path.read_bytes()).hexdigest() == expected, path
        if discovery_only:
            print('[PASS]', label, 'real PCI discovery, stable ID, no automatic binding, RAW SHA256 unchanged; removal not tested', flush=True)
        else:
            print('[PASS]', label, 'real PCI addition and removal, retired BDF reuse rejected, no automatic binding, RAW SHA256 unchanged', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--native-pcie', action='store_true', help='Use a disposable Q35 native PCIe root-port topology')
    parser.add_argument('--discovery-only', action='store_true', help='Validate actual PCI discovery and configuration-space observations without device removal')
    args = parser.parse_args()
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        run_case(args.qemu, mode, args.native_pcie, args.discovery_only)


if __name__ == '__main__':
    main()
