"""Verify persistent transactions across three real QEMU boots."""
import argparse
import struct
import tempfile
import zlib
from pathlib import Path
from test_block_write_qemu import (
    WORK, SECTOR_BYTES, SECTORS, FIRST, LAST, SIGNATURE_SECTOR,
    PREFIX as BLOCK_PREFIX, signature_byte, boot,
)

PREFIX = '[PERSISTENT-PROBE] '
SLOT_SECTORS = 16
PAYLOAD_BYTES = 15 * SECTOR_BYTES


def make_disk(path, valid_signature):
    # Nonzero guard data makes modifications outside the authorized region visible.
    data = bytearray((i * 29 + (i >> 9) * 17 + 0x5a) & 255
                     for i in range(SECTORS * SECTOR_BYTES))
    signature = bytearray(signature_byte(i) for i in range(SECTOR_BYTES))
    if not valid_signature:
        signature[-1] ^= 1
    start = SIGNATURE_SECTOR * SECTOR_BYTES
    data[start:start + SECTOR_BYTES] = signature
    data[FIRST * SECTOR_BYTES:(LAST + 1) * SECTOR_BYTES] = bytes(32 * SECTOR_BYTES)
    with path.open('xb') as output:
        output.write(data)
    return bytes(data)


def payload(updated):
    return bytes(((i * 29 + (i >> 8) * 17 + 0x53) & 255) ^ (255 if updated else 0)
                 for i in range(PAYLOAD_BYTES))


def encode_slot(sequence, data):
    assert 0 <= len(data) <= PAYLOAD_BYTES
    header = bytearray(SECTOR_BYTES)
    header[:8] = b'GRPSTOR1'
    struct.pack_into('<IQII', header, 8, 1, sequence, len(data), zlib.crc32(data))
    struct.pack_into('<I', header, 28, zlib.crc32(header))
    return bytes(header) + data + bytes(PAYLOAD_BYTES - len(data))


def expected_disk(original, updated=False):
    result = bytearray(original)
    start = FIRST * SECTOR_BYTES
    end = (LAST + 1) * SECTOR_BYTES
    result[start:end] = (encode_slot(3, payload(True)) if updated else encode_slot(1, b'')) + encode_slot(2, payload(False))
    return bytes(result)


def image_for(mode, stage):
    stem = mode + '-persistent-' + stage
    image = WORK / (stem + '.iso')
    config = WORK / (stem + '.cfg')
    assert image.is_file() and config.is_file()
    text = config.read_text(encoding='utf-8')
    assert text.count('yuanxiangos.persistent_probe=' + stage) == 2
    assert text.count('yuanxiangos.block_write=fixture') == 2
    return image


def run_case(qemu, firmware, mode, scenario):
    label = mode + '-persistent-' + scenario + ('-uefi' if firmware else '-bios')
    with tempfile.TemporaryDirectory(prefix='persistent-', dir=WORK) as name:
        directory = Path(name)
        disk = directory / 'fixture.raw'
        original = make_disk(disk, scenario != 'bad-signature')
        common = [PREFIX + 'START', PREFIX + 'PASS']
        forbidden = [PREFIX + 'TEST FAILED', PREFIX + 'POLICY REJECTED',
                     BLOCK_PREFIX + 'WRITE AND FLUSH PASS',
                     BLOCK_PREFIX + 'PREVIOUS BOOT DATA PASS',
                     BLOCK_PREFIX + 'TEST PASS']
        if scenario == 'authorized':
            required = common + [BLOCK_PREFIX + 'AUTHORIZED',
                                 BLOCK_PREFIX + 'RESTRICTED DATA RANGE ACTIVE',
                                 PREFIX + 'REAL RESET REATTACH RECOVERY PASS']
            forbidden += [BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                          PREFIX + 'WRITE AUTHORIZATION REJECTED PASS']
            boot(qemu, firmware, mode, image_for(mode, 'initialize'), disk,
                 directory, label + '-initialize', False,
                 required + [PREFIX + 'INITIAL TRANSACTION FLUSH PASS'],
                 forbidden + [PREFIX + 'PREVIOUS TRANSACTION RECOVERED PASS',
                              PREFIX + 'UPDATED TRANSACTION FLUSH PASS',
                              PREFIX + 'UPDATED TRANSACTION RECOVERED PASS'])
            expected = expected_disk(original)
            assert disk.read_bytes() == expected, 'Initial transaction disk mismatch'

            boot(qemu, firmware, mode, image_for(mode, 'update'), disk,
                 directory, label + '-update', False,
                 required + [PREFIX + 'PREVIOUS TRANSACTION RECOVERED PASS',
                             PREFIX + 'UPDATED TRANSACTION FLUSH PASS'],
                 forbidden + [PREFIX + 'INITIAL TRANSACTION FLUSH PASS',
                              PREFIX + 'UPDATED TRANSACTION RECOVERED PASS'])
            updated = expected_disk(original, updated=True)
            assert disk.read_bytes() == updated, 'Updated transaction disk mismatch'

            boot(qemu, firmware, mode, image_for(mode, 'verify'), disk,
                 directory, label + '-verify', False,
                 common + [BLOCK_PREFIX + 'AUTHORIZED',
                           PREFIX + 'UPDATED TRANSACTION RECOVERED PASS'],
                 forbidden + [PREFIX + 'INITIAL TRANSACTION FLUSH PASS',
                              PREFIX + 'UPDATED TRANSACTION FLUSH PASS',
                              PREFIX + 'REAL RESET REATTACH RECOVERY PASS'])
            assert disk.read_bytes() == updated, 'Recovery-only boot modified disk'
            print('[PASS]', label, 'three boots, exact disk comparison and transaction recovery', flush=True)
        else:
            boot(qemu, firmware, mode, image_for(mode, 'initialize'), disk,
                 directory, label, scenario == 'readonly',
                 common + [BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                           PREFIX + 'WRITE AUTHORIZATION REJECTED PASS',
                           '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE'],
                 forbidden + [BLOCK_PREFIX + 'AUTHORIZED',
                              BLOCK_PREFIX + 'RESTRICTED DATA RANGE ACTIVE',
                              PREFIX + 'INITIAL TRANSACTION FLUSH PASS',
                              PREFIX + 'UPDATED TRANSACTION FLUSH PASS',
                              PREFIX + 'REAL RESET REATTACH RECOVERY PASS'])
            assert disk.read_bytes() == original, 'Unauthorized persistent media modified'
            print('[PASS]', label, 'all disk bytes unchanged', flush=True)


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
    print(f'[PASS] Persistent transaction acceptance {passed}/{len(modes) * len(scenarios)}', flush=True)


if __name__ == '__main__':
    main()
