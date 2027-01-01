"""Bind the internal ShellWorker ELF to the current kernel build."""
import argparse
import hashlib
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    image = args.worker.read_bytes()
    if not 64 <= len(image) <= 16 * 1024 * 1024:
        parser.error('Invalid ShellWorker image size')
    if image[:7] != b'\x7fELF\x02\x01\x01' or image[16:20] != b'\x02\x00\x3e\x00':
        parser.error('ShellWorker must be a native AMD64 ET_EXEC image')
    digest = hashlib.sha256(image).digest()
    values = ', '.join(f'0x{value:02x}u' for value in digest)
    content = (
        '#ifndef YUANXIANGOS_GENERATED_SHELL_WORKER_DIGEST_H\n'
        '#define YUANXIANGOS_GENERATED_SHELL_WORKER_DIGEST_H\n'
        '#include <stdint.h>\n'
        'namespace YuanxiangOS::Security::TrustedApp {\n'
        f'constexpr uint32_t ShellWorkerBytes = {len(image)}u;\n'
        f'constexpr uint8_t ShellWorkerDigest[32] = {{{values}}};\n'
        '}\n'
        '#endif\n'
    ).encode('ascii')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.output.is_file() and args.output.read_bytes() == content:
        return
    temporary = args.output.with_suffix('.tmp')
    temporary.write_bytes(content)
    temporary.replace(args.output)
    print('[TRUSTED-APP] ShellWorker SHA-256:', digest.hex())


if __name__ == '__main__':
    main()
