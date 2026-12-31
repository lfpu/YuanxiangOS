"""Exercise real Virtio-blk updates across separate QEMU boots.

All disks are newly created regular files under the dedicated fixture root.
No physical disk, host directory sharing, network or production image is writable.
This tests durable boot decisions, not execution of an updated OS kernel.
"""
import argparse
import hashlib
import shutil
import struct
import subprocess
import tempfile
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update'
P = '[UPDATE-STORAGE-FIXTURE] '
SECTOR = 512
DISK_BYTES = 131072 * SECTOR
SIGNATURE = 2048 * SECTOR
JOURNAL = 4096 * SECTOR
A = 8192 * SECTOR
B = 40960 * SECTOR
RECOVERY = 73728 * SECTOR
SLOT_BYTES = 32768 * SECTOR
OLD = bytes((i * 37 + 0x53) & 255 for i in range(512))
NEW = bytes((i * 73 + (i >> 3) * 19 + 7) & 255 for i in range(8193))


def signature():
    prefix = b'GRAPHOS-DISPOSABLE-UPDATE-FIXTURE-V1'
    return prefix + bytes((i * 61 + (i >> 3) * 23 + 0xb9) & 255
                          for i in range(len(prefix), SECTOR))


def make_disk(path, valid=True):
    data = bytearray(b'\xa5' * DISK_BYTES)
    data[SIGNATURE:SIGNATURE+SECTOR] = signature()
    if not valid:
        data[SIGNATURE+SECTOR-1] ^= 1
    data[JOURNAL:JOURNAL+32*SECTOR] = bytes(32*SECTOR)
    data[A:A+len(OLD)] = OLD
    with path.open('xb') as stream:
        stream.write(data)
    return bytes(data)


def state(revision, phase, attempts, pending):
    candidate_release = 42 if pending else 0
    candidate_digest = hashlib.sha256(NEW).digest() if pending else bytes(32)
    return struct.pack('<8sIBBHIIQQ32sQ32s', b'GRUPSTA1', 1, 0, phase, 0,
                       attempts, 0, revision, 41, hashlib.sha256(OLD).digest(),
                       candidate_release, candidate_digest)


def record(sequence, data):
    header = bytearray(SECTOR)
    header[:8] = b'GRPSTOR1'
    struct.pack_into('<IQII', header, 8, 1, sequence, len(data), zlib.crc32(data))
    struct.pack_into('<I', header, 28, zlib.crc32(header))
    return bytes(header) + data + bytes(15*SECTOR-len(data))


def commit(expected, sequence, payload):
    slot = (sequence-1) % 2
    start = JOURNAL + slot * 16 * SECTOR
    expected[start:start+16*SECTOR] = record(sequence, payload)


def boot(qemu, firmware, mode, stage, disk, directory, label, required, readonly=False):
    resolved = disk.resolve()
    assert WORK.resolve() in resolved.parents and resolved.is_file() and not disk.is_symlink()
    assert resolved.stat().st_size == DISK_BYTES
    serial = directory / (label + '.log')
    serial.write_bytes(b'')
    iso = WORK / (mode + '-storage-' + stage + '.iso')
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(iso), '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-serial', 'file:' + str(serial), '-nic', 'none', '-no-reboot', '-no-shutdown',
               '-drive', 'if=none,id=update0,format=raw,cache=directsync,file=' + str(resolved)
               + (',readonly=on' if readonly else ''),
               '-device', 'virtio-blk-pci-non-transitional,drive=update0']
    if mode == 'headless':
        command.extend(('-vga', 'none'))
    if firmware:
        variables = directory / (label + '-vars.fd')
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        command.extend(('-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)))
    with (directory / (label + '-stderr.log')).open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                text = serial.read_text(encoding='utf-8', errors='replace')
                if P + 'FAIL' in text or P + 'BOOT POLICY REJECTED' in text:
                    raise AssertionError(label + ': guest failure; see ' + str(serial))
                if P + 'PASS' in text:
                    break
                if process.poll() is not None:
                    raise RuntimeError(label + ': QEMU exited')
                time.sleep(0.2)
            else:
                raise TimeoutError(label + ': missing completion marker')
            for marker in required:
                assert P + marker in text, (label, marker)
            assert '[BLOCK-WRITE-FIXTURE] AUTHORIZED' not in text
            assert '[UPDATE-FIXTURE] PASS' in text
            assert '[VIRTIO-BLK] MODERN PCI READY' in text
            assert '[RUNTIME] READY ' + mode.upper() in text
            if firmware:
                assert '[BOOT64] Firmware: UEFI x64' in text
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=10)
    print('PASS:', label, flush=True)


def run(qemu, firmware, mode):
    directory = Path(tempfile.mkdtemp(prefix='update-storage-', dir=WORK))
    disk = directory / 'fixture.raw'
    original = make_disk(disk)
    expected = bytearray(original)
    def run_stage(stage, label, marker, readonly=False):
        boot(qemu, firmware, mode, stage, disk, directory, label,
             ['MEDIA READ ONLY' if readonly else 'MEDIA AUTHORIZED', marker], readonly)
    run_stage('initialize', 'initialize', 'INITIAL JOURNAL COMMITTED PASS')
    commit(expected, 1, b'')
    commit(expected, 2, state(1, 0, 0, False))
    assert disk.read_bytes() == expected, 'Initialization modified unexpected bytes'
    run_stage('install', 'install', 'REAL WRITE FLUSH READBACK PENDING PASS')
    commit(expected, 3, state(2, 1, 0, True))
    commit(expected, 4, state(3, 2, 2, True))
    padded = NEW + bytes((-len(NEW)) % SECTOR)
    expected[B:B+len(padded)] = padded
    assert disk.read_bytes() == expected, 'Install modified unexpected bytes'
    for attempt in (1, 2):
        run_stage('trial', 'trial-' + str(attempt), 'DURABLE TRIAL DECISION PASS')
        commit(expected, 4+attempt, state(3+attempt, 3, 2-attempt, True))
        assert disk.read_bytes() == expected, 'Trial commit mismatch'
    run_stage('trial', 'trial-exhausted', 'TRIAL LIMIT DENIED PASS')
    assert disk.read_bytes() == expected, 'Exhausted trial modified disk'
    run_stage('rollback', 'rollback', 'DURABLE ROLLBACK STATE PASS')
    commit(expected, 7, state(6, 0, 0, False))
    assert disk.read_bytes() == expected, 'Rollback commit mismatch'
    run_stage('verify', 'readonly-verify', 'READ ONLY CONFIRMED STATE PASS', True)
    assert disk.read_bytes() == expected, 'Read-only verification modified disk'
    assert expected[A:A+SLOT_BYTES] == original[A:A+SLOT_BYTES]
    assert expected[RECOVERY:RECOVERY+SLOT_BYTES] == original[RECOVERY:RECOVERY+SLOT_BYTES]
    print('PASS: seven real boots, exact full-disk comparison, durable attempts and rollback', flush=True)

    bad = directory / 'bad-signature.raw'
    bad_original = make_disk(bad, False)
    boot(qemu, firmware, mode, 'initialize', bad, directory, 'bad-signature',
         ['MEDIA READ ONLY', 'UNAUTHORIZED MEDIA WRITE DENIED PASS'])
    assert bad.read_bytes() == bad_original
    readonly_disk = directory / 'readonly.raw'
    read_original = make_disk(readonly_disk)
    boot(qemu, firmware, mode, 'initialize', readonly_disk, directory, 'host-readonly',
         ['MEDIA READ ONLY', 'UNAUTHORIZED MEDIA WRITE DENIED PASS'], True)
    assert readonly_disk.read_bytes() == read_original
    print('PASS: unauthorized and host-read-only media remain byte-identical', flush=True)
    print('Evidence retained:', directory, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless'), default='headless')
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    firmware = args.firmware.resolve() if args.firmware else None
    if firmware and (not firmware.is_file() or not (firmware.parent/'edk2-i386-vars.fd').is_file()):
        parser.error('Invalid firmware')
    run(args.qemu, firmware, args.mode)
    print('Update storage QEMU acceptance: PASS', flush=True)


if __name__ == '__main__':
    main()
