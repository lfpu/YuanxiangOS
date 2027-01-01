"""Bind the trusted Terminal executable to the current kernel build."""
import argparse
import hashlib
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--terminal', type=Path, required=True)
    parser.add_argument('--log-viewer', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    image = args.terminal.read_bytes()
    if len(image) < 64 or len(image) > 16 * 1024 * 1024:
        parser.error('Invalid trusted Terminal image size')
    if image[:7] != b'\x7fELF\x02\x01\x01' or image[16:20] != b'\x02\x00\x3e\x00':
        parser.error('Trusted Terminal must be a native little-endian AMD64 ET_EXEC image')
    viewer = args.log_viewer.read_bytes()
    if len(viewer) < 64 or len(viewer) > 16 * 1024 * 1024:
        parser.error('Invalid trusted Log Viewer image size')
    if viewer[:7] != b'\x7fELF\x02\x01\x01' or viewer[16:20] != b'\x02\x00\x3e\x00':
        parser.error('Trusted Log Viewer must be a native little-endian AMD64 ET_EXEC image')
    viewer_digest = hashlib.sha256(viewer).digest()
    viewer_values = ', '.join(f'0x{value:02x}u' for value in viewer_digest)
    digest = hashlib.sha256(image).digest()
    values = ', '.join(f'0x{value:02x}u' for value in digest)
    content = (
        '#ifndef YUANXIANGOS_GENERATED_TRUSTED_APP_DIGEST_H\n'
        '#define YUANXIANGOS_GENERATED_TRUSTED_APP_DIGEST_H\n'
        '#include <stdint.h>\n'
        'namespace YuanxiangOS::Security::TrustedApp {\n'
        f'constexpr uint32_t TerminalBytes = {len(image)}u;\n'
        f'constexpr uint8_t TerminalDigest[32] = {{{values}}};\n'
        f'constexpr uint32_t LogViewerBytes = {len(viewer)}u;\n'
        f'constexpr uint8_t LogViewerDigest[32] = {{{viewer_values}}};\n'
        '}\n'
        '#endif\n'
    ).encode('ascii')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.output.is_file() and args.output.read_bytes() == content:
        return
    temporary = args.output.with_suffix('.tmp')
    temporary.write_bytes(content)
    temporary.replace(args.output)
    print('[TRUSTED-APP] Terminal SHA-256:', digest.hex())


if __name__ == '__main__':
    main()
