"""Verify persistent file snapshots across real VirtIO-blk QEMU boots."""
import argparse
import struct
import tempfile
import zlib
from pathlib import Path
from test_persistent_qemu import (
    WORK, FIRST, SECTOR_BYTES, SLOT_SECTORS, BLOCK_PREFIX,
    make_disk, encode_slot, image_for, boot,
)

PREFIX = '[PERSISTENT-FILES] '
CONFIG = b'port=22\n'
UPDATED = b'port=80\n'
EVENT = b'boot\n'


def encode_directory(files):
    # Independent host encoder: never use the kernel implementation to
    # calculate expected bytes. Preserve insertion order in version 1.
    assert len(files) <= 16
    header = bytearray(struct.pack('<8sII', b'GRPFILE1', 1, len(files)))
    metadata = bytearray()
    payload = bytearray()
    cursor = 16 + 48 * len(files)
    names = set()
    for name, content in files:
        encoded = name.encode('ascii')
        assert 0 < len(encoded) <= 31 and name not in names
        names.add(name)
        metadata.extend(struct.pack('<32sIIII', encoded, cursor, len(content),
                                    zlib.crc32(content), 0))
        payload.extend(content)
        cursor += len(content)
    result = bytes(header + metadata + payload)
    assert len(result) == cursor and len(result) <= 7680
    return result


def expected_file_disk(original, updated=False):
    # Sequence 4: config and log. Sequence 5: adds the empty file.
    # Sequence 7: updated config, appended log, empty file retained.
    # Sequence 8: empty file removed. Even sequences occupy slot 1.
    if updated:
        files = [('config.ini', UPDATED), ('system.log', EVENT * 2)]
        slot0 = encode_slot(7, encode_directory(files + [('empty', b'')]))
        slot1 = encode_slot(8, encode_directory(files))
    else:
        files = [('config.ini', CONFIG), ('system.log', EVENT)]
        slot0 = encode_slot(5, encode_directory(files + [('empty', b'')]))
        slot1 = encode_slot(4, encode_directory(files))
    result = bytearray(original)
    start = FIRST * SECTOR_BYTES
    end = start + 2 * SLOT_SECTORS * SECTOR_BYTES
    assert len(slot0 + slot1) == end - start
    result[start:end] = slot0 + slot1
    return bytes(result)


def run_case(qemu, firmware, mode, scenario):
    label = f'{mode}-files-{scenario}-' + ('uefi' if firmware else 'bios')
    with tempfile.TemporaryDirectory(prefix='persistent-files-', dir=WORK) as name:
        directory = Path(name)
        disk = directory / 'fixture.raw'
        original = make_disk(disk, scenario != 'bad-signature')
        common = [PREFIX + 'START', PREFIX + 'PASS']
        forbidden = [PREFIX + 'TEST FAILED', '[PERSISTENT-PROBE] START',
                     '[PERSISTENT-PROBE] POLICY REJECTED',
                     BLOCK_PREFIX + 'WRITE AND FLUSH PASS', BLOCK_PREFIX + 'TEST PASS']
        if scenario == 'authorized':
            run_authorized(qemu, firmware, mode, directory, disk, label,
                           original, common, forbidden)
        else:
            boot(qemu, firmware, mode, image_for(mode, 'files-initialize'), disk,
                 directory, label, scenario == 'readonly',
                 common + [BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                           PREFIX + 'WRITE AUTHORIZATION REJECTED PASS',
                           '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE'],
                 forbidden + [BLOCK_PREFIX + 'AUTHORIZED',
                              PREFIX + 'INITIAL FILES COMMITTED PASS',
                              PREFIX + 'UPDATED FILES COMMITTED PASS',
                              PREFIX + 'REAL RESET REATTACH RECOVERY PASS'])
            assert disk.read_bytes() == original, 'Unauthorized file volume modified'
            print('[PASS]', label, 'all disk bytes unchanged', flush=True)


def run_authorized(qemu, firmware, mode, directory, disk, label,
                   original, common, forbidden):
    common = common + [BLOCK_PREFIX + 'AUTHORIZED',
                       BLOCK_PREFIX + 'RESTRICTED DATA RANGE ACTIVE']
    forbidden = forbidden + [BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                             PREFIX + 'WRITE AUTHORIZATION REJECTED PASS']
    reset = PREFIX + 'REAL RESET REATTACH RECOVERY PASS'
    initial = PREFIX + 'INITIAL FILES COMMITTED PASS'
    previous = PREFIX + 'PREVIOUS FILES RECOVERED PASS'
    updated = PREFIX + 'UPDATED FILES COMMITTED PASS'
    recovered = PREFIX + 'UPDATED FILES RECOVERED PASS'
    boot(qemu, firmware, mode, image_for(mode, 'files-initialize'), disk,
         directory, label + '-initialize', False,
         common + [initial, reset], forbidden + [previous, updated, recovered])
    assert disk.read_bytes() == expected_file_disk(original), 'Initial file snapshot disk mismatch'

    boot(qemu, firmware, mode, image_for(mode, 'files-update'), disk,
         directory, label + '-update', False,
         common + [previous, updated, reset], forbidden + [initial, recovered])
    expected = expected_file_disk(original, updated=True)
    assert disk.read_bytes() == expected, 'Updated file snapshot disk mismatch'

    boot(qemu, firmware, mode, image_for(mode, 'files-verify'), disk,
         directory, label + '-verify', False,
         common + [recovered], forbidden + [initial, previous, updated, reset])
    assert disk.read_bytes() == expected, 'Recovery-only boot modified disk'
    print('[PASS]', label, 'three boots, file recovery and exact disk comparison', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--scenario', choices=('authorized', 'readonly', 'bad-signature', 'all'), default='all')
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    firmware = args.firmware.resolve() if args.firmware else None
    if firmware and (not firmware.is_file() or firmware.name != 'edk2-x86_64-code.fd' or not (firmware.parent / 'edk2-i386-vars.fd').is_file()):
        parser.error('Expected EDK2 x64 firmware and variable store template')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    scenarios = ('authorized', 'readonly', 'bad-signature') if args.scenario == 'all' else (args.scenario,)
    passed = 0
    for mode in modes:
        for scenario in scenarios:
            run_case(args.qemu, firmware, mode, scenario)
            passed += 1
    print(f'[PASS] Persistent file acceptance {passed}/{len(modes) * len(scenarios)}', flush=True)


if __name__ == '__main__':
    main()
