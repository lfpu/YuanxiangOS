"""Bind the isolated WebManagement executable to its acceptance kernel."""
import argparse
import hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-web-fixture'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--application', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.application.resolve() != WORK / 'WebManagement.xap':
        parser.error('WebManagement executable must be the isolated build artifact')
    if args.output.resolve() != WORK / 'kernel/generated/web_management_digest.h':
        parser.error('WebManagement digest must remain inside the isolated kernel build')
    image = args.application.read_bytes()
    if not 64 <= len(image) <= 16 * 1024 * 1024:
        parser.error('Invalid WebManagement executable size')
    if image[:7] != b'\x7fELF\x02\x01\x01' or image[16:20] != b'\x02\x00\x3e\x00':
        parser.error('WebManagement must be a native AMD64 ET_EXEC image')
    digest = hashlib.sha256(image).digest()
    values = ', '.join(f'0x{value:02x}u' for value in digest)
    content = (
        '#ifndef YUANXIANGOS_GENERATED_WEB_MANAGEMENT_DIGEST_H\n'
        '#define YUANXIANGOS_GENERATED_WEB_MANAGEMENT_DIGEST_H\n'
        '#include <stdint.h>\n'
        'namespace YuanxiangOS::Security::TrustedApp {\n'
        f'constexpr uint32_t WebManagementBytes = {len(image)}u;\n'
        f'constexpr uint8_t WebManagementDigest[32] = {{{values}}};\n'
        '}\n#endif\n'
    ).encode('ascii')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.output.is_file() and args.output.read_bytes() == content:
        return
    temporary = args.output.with_suffix('.tmp')
    temporary.write_bytes(content)
    temporary.replace(args.output)
    print('[TRUSTED-APP] Isolated WebManagement SHA-256:', digest.hex())


if __name__ == '__main__':
    main()
