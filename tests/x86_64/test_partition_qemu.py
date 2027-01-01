"""Exercise real VirtIO-blk partition discovery using disposable RAW disks."""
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
WORK = ROOT / 'build/runtime-acceptance/partition'
SECTOR_BYTES = 512
SECTORS = 8192
APPLICATIONS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker')


def wsl_path(path):
    path = Path(path).resolve()
    return '/mnt/' + path.drive[0].lower() + '/' + path.as_posix()[3:]


def crc32(data):
    return zlib.crc32(data) & 0xffffffff


def mbr_entry(data, index, kind, first, count, boot=0):
    struct.pack_into('<B3sB3sII', data, 446 + index * 16,
                     boot, bytes(3), kind, bytes(3), first, count)
    data[510:512] = bytes((0x55, 0xaa))


def gpt_header(current, alternate, array_lba, entries_crc):
    header = bytearray(SECTOR_BYTES)
    struct.pack_into('<8sIIIIQQQQ16sQIII', header, 0,
                     b'EFI PART', 0x00010000, 92, 0, 0,
                     current, alternate, 34, SECTORS - 34,
                     bytes.fromhex('123456789abcdef0123456789abcdef0'),
                     array_lba, 128, 128, entries_crc)
    struct.pack_into('<I', header, 16, crc32(header[:92]))
    return header


def create_fixture(path, scheme):
    data = bytearray(SECTORS * SECTOR_BYTES)
    if scheme == 'mbr':
        mbr_entry(data, 0, 0x83, 2048, 1024, 0x80)
        mbr_entry(data, 2, 0x0c, 4096, 2048)
    else:
        mbr_entry(data, 0, 0xee, 1, SECTORS - 1)
        entries = bytearray(128 * 128)
        type_guid = bytes.fromhex('af3dc60f838472478e793d69d8477de4')
        for index, first, count, identity, attributes in (
                (0, 2048, 1024, 1, 4), (127, 4096, 2048, 2, 0)):
            unique_guid = bytes((identity,)) + bytes(15)
            struct.pack_into('<16s16sQQQ', entries, index * 128,
                             type_guid, unique_guid, first, first + count - 1, attributes)
        checksum = crc32(entries)
        backup_lba = SECTORS - 33
        primary = gpt_header(1, SECTORS - 1, 2, checksum)
        backup = gpt_header(SECTORS - 1, 1, backup_lba, checksum)
        data[SECTOR_BYTES:2 * SECTOR_BYTES] = primary
        data[2 * SECTOR_BYTES:2 * SECTOR_BYTES + len(entries)] = entries
        offset = backup_lba * SECTOR_BYTES
        data[offset:offset + len(entries)] = entries
        data[-SECTOR_BYTES:] = backup
        if scheme == 'invalid-gpt':
            # Corrupt only the backup entry-array content, retaining original CRCs.
            data[offset + 64] ^= 1
    for lba, value in ((2048, 0xa1), (3071, 0xb2), (4096, 0xc3), (6143, 0xd4)):
        offset = lba * SECTOR_BYTES
        data[offset:offset + SECTOR_BYTES] = bytes((value,)) * SECTOR_BYTES
    with path.open('xb') as output:
        output.write(data)
    return hashlib.sha256(data).hexdigest()


def package_image(directory, mode, scheme, firmware):
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    template = template.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
    template = template.replace('set timeout=3', 'set timeout=0', 1)
    lines = template.splitlines(keepends=True)
    modified = 0
    for i, line in enumerate(lines):
        if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
            options = ' yuanxiangos.runtime_probe=1 yuanxiangos.partition_probe=' + scheme + ';'
            lines[i] = line.replace(';', options, 1)
            modified += 1
    assert modified == 2
    config = directory / 'grub.cfg'
    config.write_text(''.join(lines), encoding='utf-8')
    image = directory / 'partition.iso'
    command = ['wsl', '-d', 'Ubuntu', '-e', 'python3', 'sdk/build/package_iso.py',
               '--arch', 'x86_64', '--kernel', 'build/x86_64/kernel.bin',
               '--grub', wsl_path(config), '--output', wsl_path(image)]
    if firmware:
        command += ['--efi-image', 'build/toolchain/efi.img']
    command += ['build/applications/x86_64/' + name + '.xap' for name in APPLICATIONS]
    subprocess.run(command, cwd=ROOT, check=True, timeout=240)
    return image


def run_case(qemu, mode, scheme, readonly, firmware):
    label = mode + '-' + scheme + '-' + ('ro' if readonly else 'rw-host')
    label += '-' + (firmware.stem if firmware else 'bios')
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    with tempfile.TemporaryDirectory(prefix='partition-', dir=WORK) as directory:
        temporary = Path(directory)
        disk = temporary / 'fixture.raw'
        original_hash = create_fixture(disk, scheme)
        image = package_image(temporary, mode, scheme, firmware)
        command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown', '-nic', 'none',
                   '-drive', 'if=none,id=fixture,format=raw,file=' + str(disk) + ',readonly=' + ('on' if readonly else 'off'),
                   '-device', 'virtio-blk-pci-non-transitional,drive=fixture,logical_block_size=512,physical_block_size=512']
        if mode == 'headless':
            command += ['-vga', 'none']
        if firmware:
            vars_file = temporary / 'vars.fd'
            shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', vars_file)
            command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(vars_file)]
        required = ['[INIT] SERVICE REGISTRY SEALED', '[RUNTIME] READY ' + mode.upper(),
                    '[VIRTIO-BLK] MODERN PCI READY', '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE',
                    '[VIRTIO-BLK] HOST MEDIA READ ONLY' if readonly else '[VIRTIO-BLK] HOST MEDIA WRITABLE',
                    '[PARTITION-PROBE] START READ ONLY DIAGNOSTIC', '[PARTITION-PROBE] PASS',
                    '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
        if scheme == 'invalid-gpt':
            required.append('[PARTITION-PROBE] INVALID GPT REJECTED WITHOUT PARTIAL TABLE')
        else:
            required.append('[PARTITION-PROBE] MBR PRIMARY TABLE PASS' if scheme == 'mbr' else
                            '[PARTITION-PROBE] GPT PRIMARY BACKUP AND CRC PASS')
            required += ['[PARTITION-PROBE] RELATIVE FIRST LAST SECTOR DATA PASS',
                         '[PARTITION-PROBE] CROSS PARTITION READ REJECTED PASS']
        if firmware:
            required.append('[BOOT64] Firmware: UEFI IA32' if 'i386-code' in firmware.name else '[BOOT64] Firmware: UEFI x64')
        required.append('[FB] READY' if mode == 'desktop' else '[BOOT64] Mode: HEADLESS')
        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 90
                while time.monotonic() < deadline:
                    text = serial.read_text(errors='replace')
                    for marker in ('[PARTITION-PROBE] FAIL', '[PARTITION-PROBE] POLICY REJECTED',
                                   '[BLOCK-PROBE] FAIL', 'SELF TEST FAILED', '[CPU] EXCEPTION FAILED',
                                   '[VIRTIO-BLK] Request transport failed'):
                        assert marker not in text, (label, marker, str(serial))
                    if all(marker in text for marker in required):
                        break
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited early: ' + label)
                    time.sleep(0.2)
                else:
                    missing = [marker for marker in required if marker not in text]
                    raise RuntimeError(label + ' missing: ' + repr(missing) + '; log=' + str(serial))
                assert process.poll() is None
                assert text.count('[PARTITION-PROBE] PASS') == 1
                assert text.index('[PARTITION-PROBE] START READ ONLY DIAGNOSTIC') < text.index('[PARTITION-PROBE] PASS')
                assert text.index('[PARTITION-PROBE] PASS') < text.index('[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP')
                if scheme == 'invalid-gpt':
                    assert '[PARTITION-PROBE] RELATIVE FIRST LAST SECTOR DATA PASS' not in text
                    assert '[PARTITION-PROBE] GPT PRIMARY BACKUP AND CRC PASS' not in text
                    assert '[PARTITION-PROBE] MBR PRIMARY TABLE PASS' not in text
                if mode == 'headless':
                    assert '[FB] READY' not in text
                assert '[BLOCK-PROBE] START' not in text
            finally:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
        assert disk.stat().st_size == SECTORS * SECTOR_BYTES
        assert hashlib.sha256(disk.read_bytes()).hexdigest() == original_hash, 'Unexpected disk modification'
        print('[PASS]', label, 'partition policy verified, RAW SHA256 unchanged', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--scheme', choices=('mbr', 'gpt', 'invalid-gpt', 'all'), default='all')
    parser.add_argument('--media', choices=('readonly', 'writable', 'both'), default='both')
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    schemes = ('mbr', 'gpt', 'invalid-gpt') if args.scheme == 'all' else (args.scheme,)
    media = (True, False) if args.media == 'both' else (args.media == 'readonly',)
    firmware = args.firmware.resolve() if args.firmware else None
    for mode in modes:
        for scheme in schemes:
            for readonly in media:
                run_case(args.qemu, mode, scheme, readonly, firmware)
    print('[PASS] All requested partition acceptance cases completed', flush=True)


if __name__ == '__main__':
    main()
