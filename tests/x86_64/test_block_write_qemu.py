"""Verify restricted VirtIO-blk writes using exclusively disposable RAW disks."""
import argparse
import subprocess
import tempfile
import shutil
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/block-write'
SECTOR_BYTES = 512
SECTORS = 8192
FIRST = 4096
LAST = 4127
SIGNATURE_SECTOR = 2048
SIGNATURE = b'GRAPHOS-DISPOSABLE-BLOCK-WRITE-FIXTURE-V1'
PREFIX = '[BLOCK-WRITE-FIXTURE] '


def original_byte(sector, offset):
    return (sector * 17 + (sector >> 8) * 13 + offset * 29 + (offset >> 8) * 7 + 0x5a) & 255


def written_byte(sector, offset):
    return (sector * 31 + offset * 17 + (offset >> 4) * 11 + 0xd3) & 255


def signature_byte(offset):
    return SIGNATURE[offset] if offset < len(SIGNATURE) else (offset * 73 + (offset >> 3) * 19 + 0xa7) & 255


def make_disk(path, valid_signature):
    with path.open('xb') as output:
        for sector in range(SECTORS):
            if sector == SIGNATURE_SECTOR:
                data = bytearray(signature_byte(i) for i in range(SECTOR_BYTES))
                if not valid_signature:
                    data[-1] ^= 1
                output.write(data)
            else:
                output.write(bytes(original_byte(sector, i) for i in range(SECTOR_BYTES)))
    assert path.stat().st_size == SECTORS * SECTOR_BYTES
    return path.read_bytes()


def expected_disk(original):
    expected = bytearray(original)
    for sector in (FIRST, *range(FIRST + 8, FIRST + 16), LAST):
        start = sector * SECTOR_BYTES
        expected[start:start + SECTOR_BYTES] = bytes(written_byte(sector, i) for i in range(SECTOR_BYTES))
    return bytes(expected)


def boot(qemu, firmware, mode, image, disk, directory, label, readonly, required, forbidden, *, interrupt_barrier=None):
    if interrupt_barrier is not None:
        assert interrupt_barrier in (1, 2, 3)
        assert image.name == f'{mode}-persistent-interrupt{interrupt_barrier}.iso'
        assert f'[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER {interrupt_barrier}' in required
        assert not readonly
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    # Disk path is created internally; no external disk argument is accepted.
    assert disk.parent.resolve() == directory.resolve()
    assert disk.name == 'fixture.raw' and disk.is_file() and not disk.is_symlink()
    assert WORK.resolve() in disk.resolve().parents
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown', '-nic', 'none',
               '-drive', 'if=none,id=fixture,format=raw,cache=writeback,file=' + str(disk) + ',readonly=' + ('on' if readonly else 'off'),
               '-device', 'virtio-blk-pci-non-transitional,drive=fixture,logical_block_size=512,physical_block_size=512']
    if mode == 'headless':
        command += ['-vga', 'none']
    if firmware:
        vars_file = directory / 'vars.fd'
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', vars_file)
        command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                    '-drive', 'if=pflash,format=raw,unit=1,file=' + str(vars_file)]
        required = list(required) + ['[BOOT64] Firmware: UEFI x64']
    required = list(required) + ['[RUNTIME] READY ' + mode.upper(),
                                 '[FILE-DESCRIPTOR] PROCESS REAP PASS']
    # A deliberate transaction interruption halts before the later background
    # execution probe. Every normal boot still requires its completion.
    if interrupt_barrier is None:
        required.append('[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP')

    forbidden = list(forbidden) + [PREFIX + 'TEST FAILED',
                                   '[VIRTIO-BLK] Request transport failed',
                                   '[VIRTIO-BLK] DMA resources quarantined',
                                   '[CPU] EXCEPTION FAILED', 'SELF TEST FAILED']
    with (WORK / (label + '.stderr.log')).open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                text = serial.read_text(errors='replace')
                for marker in forbidden:
                    assert marker not in text, (label, marker)
                if all(marker in text for marker in required):
                    break
                if process.poll() is not None:
                    raise RuntimeError(label + ': QEMU exited early')
                time.sleep(0.2)
            else:
                raise RuntimeError(label + ' missing: ' + repr([m for m in required if m not in text]))
            assert process.poll() is None
            if mode == 'headless':
                assert '[FB] READY' not in text
            assert '[IRQ] PIC BACKEND SELECTED' in text
            for marker in forbidden:
                assert marker not in text, (label, marker)
        finally:
            if process.poll() is None:
                process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
    print('[PASS]', label, flush=True)


def run_case(qemu, firmware, mode, scenario):
    label = mode + '-block-write-' + scenario + ('-uefi' if firmware else '-bios')
    image = WORK / (mode + '.iso')
    assert image.is_file(), image
    with tempfile.TemporaryDirectory(prefix='disposable-', dir=WORK) as name:
        directory = Path(name)
        disk = directory / 'fixture.raw'
        original = make_disk(disk, scenario != 'bad-signature')
        if scenario == 'authorized':
            expected = expected_disk(original)
            assert expected != original
            boot(qemu, firmware, mode, image, disk, directory, label + '-first-boot', False,
                 [PREFIX + 'AUTHORIZED', PREFIX + 'RESTRICTED DATA RANGE ACTIVE',
                  PREFIX + 'WRITE BOUNDS PASS', PREFIX + 'WRITE AND FLUSH PASS',
                  PREFIX + 'RESET REATTACH DATA PASS', PREFIX + 'TEST PASS'],
                 [PREFIX + 'AUTHORIZATION REJECTED', PREFIX + 'PREVIOUS BOOT DATA PASS'])
            assert disk.read_bytes() == expected, 'First boot modified unexpected disk bytes'
            boot(qemu, firmware, mode, image, disk, directory, label + '-second-boot', False,
                 [PREFIX + 'AUTHORIZED', PREFIX + 'PREVIOUS BOOT DATA PASS', PREFIX + 'TEST PASS'],
                 [PREFIX + 'AUTHORIZATION REJECTED', PREFIX + 'WRITE AND FLUSH PASS',
                  PREFIX + 'RESET REATTACH DATA PASS'])
            assert disk.read_bytes() == expected, 'Second boot unexpectedly modified disk'
            print('[PASS]', label, 'exact disk comparison and restart persistence', flush=True)
        else:
            boot(qemu, firmware, mode, image, disk, directory, label, scenario == 'readonly',
                 [PREFIX + 'AUTHORIZATION REJECTED', '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE',
                  PREFIX + 'READ ONLY REJECTION PASS'],
                 [PREFIX + 'AUTHORIZED', PREFIX + 'WRITE AND FLUSH PASS',
                  PREFIX + 'RESTRICTED DATA RANGE ACTIVE', PREFIX + 'PREVIOUS BOOT DATA PASS'])
            assert disk.read_bytes() == original, 'Unauthorized media was modified'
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
    for mode in modes:
        for scenario in scenarios:
            run_case(args.qemu, firmware, mode, scenario)
    print('[PASS] All requested disposable block write acceptance cases completed', flush=True)


if __name__ == '__main__':
    main()
