"""Verify persistent service configuration and log batches across QEMU boots."""
import argparse
import struct
import tempfile
from pathlib import Path
from test_persistent_qemu import (
    WORK, FIRST, SECTOR_BYTES, SLOT_SECTORS, BLOCK_PREFIX,
    make_disk, encode_slot, image_for, boot,
)
from test_persistent_files_qemu import encode_directory

PREFIX = '[PERSISTENT-STATE] '
INITIAL_LOG = b'[runtime] ready; [storage] attached; '
UPDATED_LOG = INITIAL_LOG + b'[network] ready; '


def encode_config(limit):
    assert 512 <= limit <= 2048
    return struct.pack('<8sIII', b'GRSTATE1', 1, 1, limit)


def expected_state_disk(original, updated=False):
    # Sequence 3: configuration only; sequence 4: first log batch.
    # Sequence 5: updated configuration; sequence 6: second log batch.
    if updated:
        config = encode_config(512)
        slot0 = encode_slot(5, encode_directory([
            ('service.cfg', config), ('service.log', INITIAL_LOG)]))
        slot1 = encode_slot(6, encode_directory([
            ('service.cfg', config), ('service.log', UPDATED_LOG)]))
    else:
        config = encode_config(1024)
        slot0 = encode_slot(3, encode_directory([('service.cfg', config)]))
        slot1 = encode_slot(4, encode_directory([
            ('service.cfg', config), ('service.log', INITIAL_LOG)]))
    result = bytearray(original)
    start = FIRST * SECTOR_BYTES
    end = start + 2 * SLOT_SECTORS * SECTOR_BYTES
    assert len(slot0 + slot1) == end - start
    result[start:end] = slot0 + slot1
    return bytes(result)


def run_case(qemu, firmware, mode, scenario):
    label = f'{mode}-state-{scenario}-' + ('uefi' if firmware else 'bios')
    with tempfile.TemporaryDirectory(prefix='persistent-state-', dir=WORK) as name:
        directory = Path(name)
        disk = directory / 'fixture.raw'
        original = make_disk(disk, scenario != 'bad-signature')
        common = [PREFIX + 'START', PREFIX + 'PASS']
        forbidden = [PREFIX + 'TEST FAILED', '[PERSISTENT-PROBE] START',
                     '[PERSISTENT-PROBE] POLICY REJECTED', '[PERSISTENT-FILES] START',
                     BLOCK_PREFIX + 'WRITE AND FLUSH PASS', BLOCK_PREFIX + 'TEST PASS']
        if scenario == 'authorized':
            run_authorized(qemu, firmware, mode, directory, disk, label,
                           original, common, forbidden)
        else:
            boot(qemu, firmware, mode, image_for(mode, 'state-initialize'), disk,
                 directory, label, scenario == 'readonly',
                 common + [BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                           PREFIX + 'WRITE AUTHORIZATION REJECTED PASS',
                           '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE'],
                 forbidden + [BLOCK_PREFIX + 'AUTHORIZED',
                              PREFIX + 'INITIAL CONFIG AND BATCH COMMITTED PASS',
                              PREFIX + 'UPDATED CONFIG AND BATCH COMMITTED PASS',
                              PREFIX + 'REAL RESET REATTACH RECOVERY PASS'])
            assert disk.read_bytes() == original, 'Unauthorized service volume modified'
            print('[PASS]', label, 'all disk bytes unchanged', flush=True)


def run_authorized(qemu, firmware, mode, directory, disk, label,
                   original, common, forbidden):
    common = common + [BLOCK_PREFIX + 'AUTHORIZED',
                       BLOCK_PREFIX + 'RESTRICTED DATA RANGE ACTIVE']
    forbidden = forbidden + [BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                             PREFIX + 'WRITE AUTHORIZATION REJECTED PASS']
    reset = PREFIX + 'REAL RESET REATTACH RECOVERY PASS'
    initial = PREFIX + 'INITIAL CONFIG AND BATCH COMMITTED PASS'
    previous = PREFIX + 'PREVIOUS CONFIG AND LOG RECOVERED PASS'
    updated = PREFIX + 'UPDATED CONFIG AND BATCH COMMITTED PASS'
    recovered = PREFIX + 'UPDATED CONFIG AND LOG RECOVERED PASS'
    boot(qemu, firmware, mode, image_for(mode, 'state-initialize'), disk,
         directory, label + '-initialize', False,
         common + [initial, reset], forbidden + [previous, updated, recovered])
    assert disk.read_bytes() == expected_state_disk(original), 'Initial service state disk mismatch'

    boot(qemu, firmware, mode, image_for(mode, 'state-update'), disk,
         directory, label + '-update', False,
         common + [previous, updated, reset], forbidden + [initial, recovered])
    expected = expected_state_disk(original, updated=True)
    assert disk.read_bytes() == expected, 'Updated service state disk mismatch'

    boot(qemu, firmware, mode, image_for(mode, 'state-verify'), disk,
         directory, label + '-verify', False,
         common + [recovered], forbidden + [initial, previous, updated, reset])
    assert disk.read_bytes() == expected, 'Recovery-only boot modified disk'
    print('[PASS]', label, 'three boots, configuration and log recovery, exact disk comparison', flush=True)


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
    print(f'[PASS] Persistent service state acceptance {passed}/{len(modes) * len(scenarios)}', flush=True)


if __name__ == '__main__':
    main()
