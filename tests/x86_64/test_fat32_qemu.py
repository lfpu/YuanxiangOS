"""Exercise the real FAT32 VFS backend over disposable VirtIO-blk RAW disks."""
import argparse
import hashlib
import shutil
import struct
import subprocess
import tempfile
import time
from pathlib import Path
from test_partition_qemu import wsl_path, mbr_entry, APPLICATIONS

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/fat32'
SECTOR_BYTES = 512
PARTITION_START = 2048
PARTITION_SECTORS = 70000
DISK_SECTORS = PARTITION_START + PARTITION_SECTORS + 16
RESERVED = 32
FAT_SECTORS = 600
DATA_START = RESERVED + 2 * FAT_SECTORS
PREFIX = '[FAT32-PROBE] '


def pattern(offset):
    return (offset * 29 + (offset >> 8) * 17 + 0x53) & 255


def create_fixture(path, scenario):
    data = bytearray(DISK_SECTORS * SECTOR_BYTES)
    mbr_entry(data, 0, 0x0c, PARTITION_START, PARTITION_SECTORS)

    def sector(relative):
        return (PARTITION_START + relative) * SECTOR_BYTES

    def cluster(number):
        return sector(DATA_START + number - 2)

    def fat(number, following):
        for copy in range(2):
            struct.pack_into('<I', data, sector(RESERVED + copy * FAT_SECTORS) + number * 4, following)

    def entry(offset, name, attributes, first, size):
        assert len(name) == 11
        data[offset:offset + 32] = bytes(32)
        data[offset:offset + 11] = name
        data[offset + 11] = attributes
        struct.pack_into('<H', data, offset + 20, first >> 16)
        struct.pack_into('<H', data, offset + 26, first & 0xffff)
        struct.pack_into('<I', data, offset + 28, size)

    boot = sector(0)
    data[boot:boot + 3] = bytes((0xeb, 0x58, 0x90))
    data[boot + 3:boot + 11] = b'YUANXIANGOS '
    struct.pack_into('<H', data, boot + 11, SECTOR_BYTES)
    data[boot + 13] = 1
    struct.pack_into('<H', data, boot + 14, RESERVED)
    data[boot + 16] = 2
    data[boot + 21] = 0xf8
    struct.pack_into('<I', data, boot + 28, PARTITION_START)
    struct.pack_into('<I', data, boot + 32, PARTITION_SECTORS)
    struct.pack_into('<I', data, boot + 36, FAT_SECTORS)
    struct.pack_into('<I', data, boot + 44, 2)
    data[boot + 510:boot + 512] = bytes((0x55, 0xaa))
    for index, value in ((0, 0x0ffffff8), (1, 0x0fffffff), (2, 0x0fffffff),
                         (3, 0x0fffffff), (4, 7), (7, 9), (9, 0x0fffffff)):
        fat(index, value)
    root = cluster(2)
    entry(root, b'YUANXIANGOS    ', 0x08, 0, 0)
    entry(root + 32, b'DELETED TXT', 0x20, 0, 0)
    data[root + 32] = 0xe5
    entry(root + 64, b'DATA       ', 0x10, 3, 0)
    entry(root + 96, b'EMPTY   TXT', 0x20, 0, 0)
    entry(root + 128, b'ZERO    BIN', 0x20, 0, 0)
    entry(cluster(3), b'PAYLOAD BIN', 0x20, 4, 1300)
    chain = (4, 7, 9)
    for offset in range(1300):
        data[cluster(chain[offset // SECTOR_BYTES]) + offset % SECTOR_BYTES] = pattern(offset)
    if scenario == 'invalid-bpb':
        struct.pack_into('<I', data, boot + 32, PARTITION_SECTORS + 1)
    elif scenario == 'cycle':
        fat(7, 4)
    elif scenario == 'mirror-mismatch':
        struct.pack_into('<I', data, sector(RESERVED + FAT_SECTORS) + 7 * 4, 8)
    with path.open('xb') as output:
        output.write(data)
    return hashlib.sha256(data).hexdigest()


def package_image(directory, mode, scenario, firmware):
    text = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    text = text.replace('set default=0', 'set default=' + ('5' if mode == 'headless' else '0'), 1)
    text = text.replace('set timeout=3', 'set timeout=0', 1)
    lines = text.splitlines(keepends=True)
    modified = 0
    for i, line in enumerate(lines):
        if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
            lines[i] = line.replace(';', ' yuanxiangos.runtime_probe=1 yuanxiangos.fat32_probe=' + scenario + ';', 1)
            modified += 1
    assert modified == 2
    config = directory / 'grub.cfg'
    config.write_text(''.join(lines), encoding='utf-8')
    image = directory / 'fat32.iso'
    command = ['wsl', '-d', 'Ubuntu', '-e', 'python3', 'sdk/build/package_iso.py',
               '--arch', 'x86_64', '--kernel', 'build/x86_64/kernel.bin',
               '--grub', wsl_path(config), '--output', wsl_path(image)]
    if firmware:
        command += ['--efi-image', 'build/toolchain/efi.img']
    command += ['build/applications/x86_64/' + name + '.xap' for name in APPLICATIONS]
    subprocess.run(command, cwd=ROOT, check=True, timeout=240)
    return image


def run_case(qemu, firmware, mode, scenario, readonly):
    label = mode + '-fat32-' + scenario + ('-ro' if readonly else '-rw-host')
    label += '-uefi' if firmware else '-bios'
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    with tempfile.TemporaryDirectory(prefix='fat32-', dir=WORK) as name:
        directory = Path(name)
        disk = directory / 'fixture.raw'
        original_hash = create_fixture(disk, scenario)
        image = package_image(directory, mode, scenario, firmware)
        assert disk.parent.resolve() == directory.resolve()
        assert disk.is_file() and not disk.is_symlink()
        command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown', '-nic', 'none',
                   '-drive', 'if=none,id=fixture,format=raw,file=' + str(disk) + ',readonly=' + ('on' if readonly else 'off'),
                   '-device', 'virtio-blk-pci-non-transitional,drive=fixture,logical_block_size=512,physical_block_size=512']
        if mode == 'headless':
            command += ['-vga', 'none']
        if firmware:
            vars_file = directory / 'vars.fd'
            shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', vars_file)
            command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(vars_file)]
        required = ['[MEM] READY', '[INIT] SERVICE REGISTRY SEALED',
                    '[VIRTIO-BLK] MODERN PCI READY', '[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE',
                    '[VIRTIO-BLK] HOST MEDIA READ ONLY' if readonly else '[VIRTIO-BLK] HOST MEDIA WRITABLE',
                    '[IRQ] PIC BACKEND SELECTED', '[RUNTIME] READY ' + mode.upper(),
                    '[FILE-DESCRIPTOR] PROCESS REAP PASS',
                    '[FILE-VIEW] RING3 PATH ISOLATION AND REAP PASS',
                    PREFIX + 'START READ ONLY DIAGNOSTIC', PREFIX + 'PASS',
                    '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
        if firmware:
            required.append('[BOOT64] Firmware: UEFI x64')
        required.append('[FB] READY' if mode == 'desktop' else '[BOOT64] Mode: HEADLESS')
        scenario_markers = {
            'valid': [PREFIX + 'DIRECTORY AND SHORT NAME LOOKUP PASS',
                      PREFIX + 'PAGE CACHE FILL AND SHARED HITS PASS',
                  PREFIX + 'FRAGMENTED DATA EOF AND HANDLE LIFECYCLE PASS'],
            'invalid-bpb': [PREFIX + 'INVALID BPB REJECTED PASS'],
            'cycle': [PREFIX + 'CYCLIC CHAIN REJECTED PASS'],
            'mirror-mismatch': [PREFIX + 'FAT MIRROR MISMATCH REJECTED PASS'],
            'lifecycle': [PREFIX + 'MANAGED STOP REBIND CYCLE PASS',
                      PREFIX + 'PAGE CACHE GENERATION AND REMOUNT ISOLATION PASS',
                          PREFIX + 'STALE MEDIA AND HANDLE ISOLATION PASS',
                          PREFIX + 'STORAGE MANAGER AND DMA RECLAMATION PASS'],
        }
        required += scenario_markers[scenario]
        if scenario != 'invalid-bpb':
            required.append(PREFIX + 'UNMOUNT AND EMBEDDED ROOT RESTORATION PASS')
        forbidden = [PREFIX + 'FAIL', PREFIX + 'POLICY REJECTED',
                     PREFIX + 'UNSAFE MOUNT RETAINED', '[BLOCK-WRITE-FIXTURE]',
                     '[VIRTIO-BLK] Request transport failed', '[CPU] EXCEPTION FAILED', 'SELF TEST FAILED']
        for other, markers in scenario_markers.items():
            if other != scenario:
                forbidden += markers

        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 90
                while time.monotonic() < deadline:
                    text = serial.read_text(errors='replace')
                    for marker in forbidden:
                        assert marker not in text, (label, marker, str(serial))
                    if all(marker in text for marker in required):
                        break
                    if process.poll() is not None:
                        raise RuntimeError(label + ': QEMU exited early')
                    time.sleep(0.2)
                else:
                    missing = [marker for marker in required if marker not in text]
                    raise RuntimeError(label + ' missing: ' + repr(missing) + '; log=' + str(serial))
                assert process.poll() is None
                assert text.count(PREFIX + 'PASS') == 1
                if scenario == 'lifecycle':
                    assert text.count(PREFIX + 'MANAGED STOP REBIND CYCLE PASS') == 3
                    assert text.count(PREFIX + 'PAGE CACHE GENERATION AND REMOUNT ISOLATION PASS') == 3
                    assert text.count('[VIRTIO-BLK] STOPPED AND DMA RELEASED') == 3
                    assert text.count('[VIRTIO-BLK] ORIGINAL DEVICE ID REATTACHED') == 3
                    assert '[VIRTIO-BLK] DMA resources quarantined' not in text
                    assert '[VIRTIO-BLK] DEVICE IDENTITY LOST' not in text
                assert text.count(PREFIX + 'START READ ONLY DIAGNOSTIC') == 1
                assert text.index(PREFIX + 'START READ ONLY DIAGNOSTIC') < text.index(PREFIX + 'PASS')
                assert text.index(PREFIX + 'PASS') < text.index('[RUNTIME-PROBE] START TWO BACKGROUND PROCESSES')
                assert text.count(PREFIX + 'UNMOUNT AND EMBEDDED ROOT RESTORATION PASS') == int(scenario != 'invalid-bpb')
                assert text.count('[FILE-DESCRIPTOR] CPL3 VALIDATION PASS') == 4
                assert '[BLOCK-PROBE] START' not in text
                assert '[PARTITION-PROBE] START' not in text
                if mode == 'headless':
                    assert '[FB] READY' not in text
            finally:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
        assert disk.stat().st_size == DISK_SECTORS * SECTOR_BYTES
        assert hashlib.sha256(disk.read_bytes()).hexdigest() == original_hash, 'Unexpected FAT32 disk modification'
        print('[PASS]', label, 'FAT32 policy verified, RAW SHA256 unchanged', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--scenario', choices=('valid', 'invalid-bpb', 'cycle', 'mirror-mismatch', 'lifecycle', 'all'), default='all')
    parser.add_argument('--media', choices=('readonly', 'writable', 'both'), default='both')
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    firmware = args.firmware.resolve() if args.firmware else None
    if firmware and (not firmware.is_file() or firmware.name != 'edk2-x86_64-code.fd' or not (firmware.parent / 'edk2-i386-vars.fd').is_file()):
        parser.error('Expected EDK2 x64 firmware and variable store template')
    WORK.mkdir(parents=True, exist_ok=True)
    targets = ['all', 'apps']
    if firmware:
        targets.append('efi-image')
    subprocess.run(['wsl', '-d', 'Ubuntu', '-e', 'make', '-f', 'Makefile.x86_64', '-j4', *targets], cwd=ROOT, check=True, timeout=240)
    assert b'[BLOCK-WRITE-FIXTURE]' not in (ROOT / 'build/x86_64/kernel.bin').read_bytes()
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    scenarios = ('valid', 'invalid-bpb', 'cycle', 'mirror-mismatch') if args.scenario == 'all' else (args.scenario,)
    media = (True, False) if args.media == 'both' else (args.media == 'readonly',)
    passed = 0
    for mode in modes:
        for scenario in scenarios:
            for readonly in media:
                run_case(args.qemu, firmware, mode, scenario, readonly)
                passed += 1
    print(f'[PASS] FAT32 acceptance {passed}/{len(modes) * len(scenarios) * len(media)}', flush=True)


if __name__ == '__main__':
    main()
