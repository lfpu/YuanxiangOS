"""Validate the YuanxiangOS AMD64 kernel ELF header."""
import struct
import sys
from pathlib import Path


def main():
    if len(sys.argv) != 2:
        raise SystemExit('Usage: verify_elf64.py KERNEL')
    path = Path(sys.argv[1])
    with path.open('rb') as stream:
        header = stream.read(64)
    if (len(header) != 64 or header[:4] != b'\x7fELF' or
            header[4] != 2 or header[5] != 1 or
            struct.unpack_from('<HH', header, 16) != (2, 62)):
        raise SystemExit('[ERROR] Invalid AMD64 ELF64 executable: ' + str(path))
    print('[PASS] Valid AMD64 ELF64 ET_EXEC kernel')


if __name__ == '__main__':
    main()
