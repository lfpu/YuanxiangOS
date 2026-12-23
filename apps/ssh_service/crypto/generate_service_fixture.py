import base64
import struct
import sys
from pathlib import Path
from cryptography.hazmat.primitives.asymmetric import ed25519
from cryptography.hazmat.primitives.serialization import Encoding, PrivateFormat, PublicFormat, NoEncryption


def main():
    if len(sys.argv) != 2:
        raise SystemExit('Usage: generate_service_fixture.py CLIENT_PUBLIC_KEY')
    fields = Path(sys.argv[1]).read_text(encoding='ascii').split()
    if len(fields) < 2 or fields[0] != 'ssh-ed25519':
        raise ValueError('Expected Ed25519 public key')
    blob = base64.b64decode(fields[1], validate=True)
    prefix = struct.pack('!I', 11) + b'ssh-ed25519' + struct.pack('!I', 32)
    if len(blob) != 51 or not blob.startswith(prefix):
        raise ValueError('Invalid public key encoding')
    authorized = blob[len(prefix):]
    if not any(authorized):
        raise ValueError('Invalid authorized key')
    host = ed25519.Ed25519PrivateKey.generate()
    seed = host.private_bytes(Encoding.Raw, PrivateFormat.Raw, NoEncryption())
    public = host.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    directory = Path(__file__).resolve().parents[3] / 'build/ssh-service-fixture'
    directory.mkdir(parents=True, exist_ok=True)
    lines = ['#pragma once', '// Disposable QEMU integration fixture. Never distribute or deploy.']
    for name, value in (('fixture_authorized_key', authorized), ('fixture_host_seed', seed), ('fixture_host_public', public)):
        lines.append('static constexpr unsigned char ' + name + '[32] = {' + ','.join(map(str, value)) + '};')
    (directory / 'service_fixture.h').write_text('\n'.join(lines) + '\n', encoding='ascii')
    (directory / 'host_key.pub').write_bytes(host.public_key().public_bytes(Encoding.OpenSSH, PublicFormat.OpenSSH) + b'\n')
    print('[PASS] Disposable service fixture generated; public host identity exported')


if __name__ == '__main__':
    main()
