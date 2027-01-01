"""Create an explicitly authorized, private YuanxiangOS SSH deployment configuration."""
import argparse
import base64
import struct
import os
from pathlib import Path
from cryptography.hazmat.primitives.asymmetric import ed25519
from cryptography.hazmat.primitives.serialization import Encoding, PrivateFormat, PublicFormat, NoEncryption

ROOT = Path(__file__).resolve().parents[2]


def public_key(path):
    fields = path.read_text(encoding='ascii').strip().split()
    if len(fields) < 2 or fields[0] != 'ssh-ed25519':
        raise ValueError('Expected an OpenSSH Ed25519 public key')
    blob = base64.b64decode(fields[1], validate=True)
    prefix = struct.pack('!I', 11) + b'ssh-ed25519' + struct.pack('!I', 32)
    if len(blob) != 51 or not blob.startswith(prefix) or not any(blob[19:]):
        raise ValueError('Invalid Ed25519 public key')
    return blob[19:]


def exclusive_write(path, data):
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, 'wb') as stream:
        stream.write(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--authorized-key', required=True, type=Path)
    parser.add_argument('--port', type=int, default=2222)
    parser.add_argument('--name', default='test')
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error('Invalid port')
    if not args.name or not all(c.isascii() and (c.isalnum() or c in '-_') for c in args.name):
        parser.error('Invalid deployment name')
    authorized = public_key(args.authorized_key)
    directory = ROOT / 'build/ssh-deployment' / args.name
    directory.mkdir(parents=True, exist_ok=True, mode=0o700)
    config = directory / 'ssh-config.bin'
    host_public = directory / 'host_key.pub'
    if config.exists() or host_public.exists():
        parser.error('Deployment already exists; refusing to replace its host identity')
    host = ed25519.Ed25519PrivateKey.generate()
    seed = host.private_bytes(Encoding.Raw, PrivateFormat.Raw, NoEncryption())
    public = host.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    payload = struct.pack('<II', 1, args.port) + authorized + seed + public
    assert len(payload) == 104
    exclusive_write(config, payload)
    exclusive_write(host_public, host.public_key().public_bytes(Encoding.OpenSSH, PublicFormat.OpenSSH) + b'\n')
    print('[PASS] Independent SSH deployment identity generated')
    print('Public host key:', host_public)
    print('[WARNING] Deployment configuration contains a host private key. Keep it and any provisioned ISO private; never commit or distribute them.')
    print('[WARNING] On Windows, restrict access using NTFS permissions; POSIX file modes alone are insufficient.')


if __name__ == '__main__':
    main()
