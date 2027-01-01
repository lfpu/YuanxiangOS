"""Validate native LLVM output against the basic YuanxiangOS ELF/Manifest contract."""
import argparse
import struct
import subprocess
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate(path, llvm):
    data = path.read_bytes()
    require(64 <= len(data) <= 4 * 1024 * 1024, 'ELF file size')
    require(data[:7] == b'\x7fELF\x02\x01\x01', 'ELF64 little-endian identification')
    h = struct.unpack_from('<16sHHIQQQIHHHHHH', data)
    require(h[1:4] == (2, 62, 1), 'AMD64 ET_EXEC required')
    require(h[7:10] == (0, 64, 56), 'ELF header sizes or flags')
    entry, phoff, shoff = h[4:7]
    phnum, shentsize, shnum, shstr = h[10:14]
    require(0 < phnum <= 32 and phoff >= 64 and phoff + phnum * 56 <= len(data), 'Program header bounds')
    ranges = []
    entry_valid = False
    for i in range(phnum):
        typ, flags, offset, address, physical, filesz, memsz, align = struct.unpack_from('<IIQQQQQQ', data, phoff + i * 56)
        if typ == 0:
            continue
        if typ == 0x6474e551:
            require(not flags & 1, 'Executable stack')
            continue
        require(typ == 1, 'Unsupported segment type')
        require(memsz > 0 and filesz <= memsz and offset + filesz <= len(data), 'Segment bounds')
        require(flags in (4, 5, 6), 'Invalid segment permissions')
        require(address >= 0x8000000000 and address + memsz <= 0x800000000000, 'User address range')
        require(address % 4096 == offset % 4096, 'Page congruence')
        require(align <= 1 or (align & (align - 1) == 0 and address % align == offset % align), 'Segment alignment')
        start, end = address // 4096, (address + memsz + 4095) // 4096
        require(all(end <= lo or start >= hi for lo, hi in ranges), 'Overlapping segments')
        ranges.append((start, end))
        entry_valid |= bool(flags & 1 and address <= entry < address + filesz)
    require(entry_valid, 'Entry must be in file-backed executable segment')
    require(shentsize == 64 and 0 < shnum <= 256 and 0 < shstr < shnum and shoff >= 64 and shoff + shnum * 64 <= len(data), 'Section header bounds')
    sections = [struct.unpack_from('<IIQQQQIIQQ', data, shoff + i * 64) for i in range(shnum)]
    names = sections[shstr]
    require(names[1] == 3 and names[4] + names[5] <= len(data), 'Section name table')
    strings = data[names[4]:names[4] + names[5]]
    manifests = []
    for section in sections[1:]:
        require(section[0] < len(strings), 'Section name offset')
        name = strings[section[0]:].split(b'\0', 1)[0]
        if name == b'.yuanxiangos.manifest':
            require(section[1] == 1 and section[5] == 320 and section[4] + 320 <= len(data), 'Manifest section bounds')
            manifests.append(data[section[4]:section[4] + 320])
    require(len(manifests) == 1, 'Exactly one Manifest required')
    require(struct.unpack_from('<4I', manifests[0]) == (0x50504147, 2, 320, 0x00040000), 'Manifest/ABI signature')
    undefined = subprocess.run([str(llvm / 'llvm-nm.exe'), '--undefined-only', str(path)], check=True, capture_output=True, text=True)
    require(not undefined.stdout.strip(), 'Unresolved symbols')
    print(f'[PASS] {path.name}: {len(data)} bytes, {len(ranges)} load segments, Manifest V2, no unresolved symbols')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('application', type=Path)
    parser.add_argument('--llvm', type=Path, required=True)
    args = parser.parse_args()
    validate(args.application, args.llvm)


if __name__ == '__main__':
    main()
