"""Verify recovery after QEMU process termination at completed Flush barriers."""
import argparse
import tempfile
from pathlib import Path
from test_persistent_qemu import (
    WORK, FIRST, SECTOR_BYTES, PREFIX, BLOCK_PREFIX,
    make_disk, expected_disk, payload, image_for, boot,
)


def interrupted_disk(original, barrier):
    assert barrier in (1, 2, 3)
    if barrier == 3:
        return expected_disk(original, updated=True)
    result = bytearray(expected_disk(original))
    start = FIRST * SECTOR_BYTES
    result[start:start + SECTOR_BYTES] = bytes(SECTOR_BYTES)
    if barrier == 2:
        data = payload(True)
        result[start + SECTOR_BYTES:start + SECTOR_BYTES + len(data)] = data
    return bytes(result)


def run_case(qemu, firmware, mode, barrier):
    label = f'{mode}-interrupt{barrier}-' + ('uefi' if firmware else 'bios')
    with tempfile.TemporaryDirectory(prefix='persistent-interruption-', dir=WORK) as name:
        directory = Path(name)
        disk = directory / 'fixture.raw'
        original = make_disk(disk, True)
        common = [PREFIX + 'START', BLOCK_PREFIX + 'AUTHORIZED',
                  BLOCK_PREFIX + 'RESTRICTED DATA RANGE ACTIVE']
        forbidden = [PREFIX + 'TEST FAILED', PREFIX + 'POLICY REJECTED',
                     BLOCK_PREFIX + 'AUTHORIZATION REJECTED',
                     BLOCK_PREFIX + 'WRITE AND FLUSH PASS', BLOCK_PREFIX + 'TEST PASS']
        boot(qemu, firmware, mode, image_for(mode, 'initialize'), disk,
             directory, label + '-initialize', False,
             common + [PREFIX + 'INITIAL TRANSACTION FLUSH PASS',
                       PREFIX + 'REAL RESET REATTACH RECOVERY PASS', PREFIX + 'PASS'],
             forbidden + [PREFIX + 'INTERRUPT AFTER BARRIER'])
        assert disk.read_bytes() == expected_disk(original), 'Initial disk mismatch'

        # The guest halts with interrupts disabled at the chosen barrier.
        # The shared boot helper terminates that QEMU process after the marker.
        marker = PREFIX + f'INTERRUPT AFTER BARRIER {barrier}'
        other_markers = [PREFIX + f'INTERRUPT AFTER BARRIER {i}'
                         for i in (1, 2, 3) if i != barrier]
        boot(qemu, firmware, mode, image_for(mode, f'interrupt{barrier}'), disk,
             directory, label + '-terminate', False,
             common + [PREFIX + 'PREVIOUS TRANSACTION RECOVERED PASS', marker],
             forbidden + other_markers + [PREFIX + 'PASS',
                         PREFIX + 'UPDATED TRANSACTION FLUSH PASS',
                         PREFIX + 'REAL RESET REATTACH RECOVERY PASS',
                         '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP'],
             interrupt_barrier=barrier)
        expected = interrupted_disk(original, barrier)
        assert disk.read_bytes() == expected, (label, 'Interrupted disk mismatch')

        stage = 'verify' if barrier == 3 else 'verify-previous'
        recovered = ('UPDATED TRANSACTION RECOVERED PASS' if barrier == 3 else
                     'INTERRUPTED TRANSACTION PREVIOUS PAYLOAD RECOVERED PASS')
        boot(qemu, firmware, mode, image_for(mode, stage), disk,
             directory, label + '-recover', False,
             common + [PREFIX + recovered, PREFIX + 'PASS'],
             forbidden + [PREFIX + 'INTERRUPT AFTER BARRIER',
                          PREFIX + 'INITIAL TRANSACTION FLUSH PASS',
                          PREFIX + 'UPDATED TRANSACTION FLUSH PASS',
                          PREFIX + 'REAL RESET REATTACH RECOVERY PASS'])
        assert disk.read_bytes() == expected, 'Recovery modified disk'
        print('[PASS]', label, 'sequence', 3 if barrier == 3 else 2,
              'recovered; exact disk comparison passed', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--barrier', choices=('1', '2', '3', 'all'), default='all')
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    firmware = args.firmware.resolve() if args.firmware else None
    if firmware and (not firmware.is_file() or firmware.name != 'edk2-x86_64-code.fd' or not (firmware.parent / 'edk2-i386-vars.fd').is_file()):
        parser.error('Expected EDK2 x64 firmware and variable store template')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    barriers = (1, 2, 3) if args.barrier == 'all' else (int(args.barrier),)
    passed = 0
    for mode in modes:
        for barrier in barriers:
            run_case(args.qemu, firmware, mode, barrier)
            passed += 1
    print(f'[PASS] Persistent interruption acceptance {passed}/{len(modes) * len(barriers)}', flush=True)


if __name__ == '__main__':
    main()
