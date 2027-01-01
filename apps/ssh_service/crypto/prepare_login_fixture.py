from pathlib import Path
from cryptography.hazmat.primitives.asymmetric import ed25519
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
import base64
import struct
import sys


def main():
    if len(sys.argv) != 2:
        raise SystemExit('Usage: prepare_login_fixture.py PUBLIC_KEY_FILE')
    source = Path(sys.argv[1])
    fields = source.read_text(encoding='ascii').strip().split()
    if len(fields) < 2 or fields[0] != 'ssh-ed25519':
        raise ValueError('Expected OpenSSH Ed25519 public key')
    blob = base64.b64decode(fields[1], validate=True)
    if len(blob) != 51 or blob[:4] != struct.pack('!I', 11) or blob[4:15] != b'ssh-ed25519' or blob[15:19] != struct.pack('!I', 32):
        raise ValueError('Invalid SSH public key blob')
    key = blob[19:]
    if not any(key):
        raise ValueError('Invalid zero public key')
    parsed = ed25519.Ed25519PublicKey.from_public_bytes(key)
    if parsed.public_bytes(Encoding.Raw, PublicFormat.Raw) != key:
        raise ValueError('Invalid key encoding')
    target = Path(__file__).resolve().parents[3] / 'build/ssh-crypto-src/login_fixture.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text('#ifndef YUANXIANGOS_LOGIN_FIXTURE_H\n#define YUANXIANGOS_LOGIN_FIXTURE_H\n// Isolated login fixture; public key only.\nstatic const unsigned char login_public_key[32] = {' + ','.join(map(str, key)) + '};\n#endif\n', encoding='ascii')
    print('[PASS] Explicit test public key prepared; no private key embedded')


if __name__ == '__main__':
    main()
