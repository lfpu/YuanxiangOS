"""Generate disposable Ed25519 vectors using the installed OpenSSL CLI.

No OpenSSL development headers, Python cryptography package or network needed.
Private keys remain in a temporary directory and are never emitted into headers.
"""
from pathlib import Path
import hashlib
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'build/phase74-update/host'


def openssl(*args):
    subprocess.run(['openssl', *map(str, args)], check=True, stdout=subprocess.DEVNULL)


def array(name, data):
    rows = [', '.join(f'0x{byte:02x}' for byte in data[i:i+16])
            for i in range(0, len(data), 16)]
    return f'inline constexpr unsigned char {name}[{len(data)}] = {{\n    ' + ',\n    '.join(rows) + '\n};\n'


def manifest(image, release=42, purpose=1, architecture=1, reserved=0, length=None):
    return struct.pack('<8sIIIIQQ32s8s', b'GRUPDAT1', 1, architecture, purpose,
                       reserved, release, len(image) if length is None else length,
                       hashlib.sha256(image).digest(), bytes(8))


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    image = bytes((i * 73 + (i >> 3) * 19 + 7) & 255 for i in range(8193))
    with tempfile.TemporaryDirectory(prefix='signing-', dir=OUT) as directory:
        work = Path(directory)
        key = work / 'trusted.pem'
        foreign = work / 'foreign.pem'
        for private in (key, foreign):
            openssl('genpkey', '-algorithm', 'ED25519', '-out', private)
            private.chmod(0o600)
        def public(private):
            der = work / 'public.der'
            openssl('pkey', '-in', private, '-pubout', '-outform', 'DER', '-out', der)
            result = der.read_bytes()
            assert len(result) == 44 and result[:12] == bytes.fromhex('302a300506032b6570032100')
            return result[12:]
        trusted_public = public(key)
        foreign_public = public(foreign)
        def signed(data, private=key):
            message = work / 'manifest.bin'
            signature = work / 'signature.bin'
            message.write_bytes(data)
            openssl('pkeyutl', '-sign', '-rawin', '-inkey', private, '-in', message, '-out', signature)
            result = signature.read_bytes()
            assert len(data) == 80 and len(result) == 64
            return data + result
        normal = signed(manifest(image))
        vectors = {
            'TrustedKey': trusted_public,
            'ForeignKey': foreign_public,
            'ValidEnvelope': normal,
            'ForeignEnvelope': signed(manifest(image), foreign),
            'RecoveryEnvelope': signed(manifest(image, purpose=2)),
            'WrongArchitecture': signed(manifest(image, architecture=2)),
            'ReservedEnvelope': signed(manifest(image, reserved=1)),
            'OversizedEnvelope': signed(manifest(image, length=128*1024*1024+1)),
            'ReplayEnvelope': signed(manifest(image, release=41)),
        }
        # S+L encodes the same group scalar but is forbidden by RFC8032.
        malleable = bytearray(normal)
        order = 2**252 + 27742317777372353535851937790883648493
        scalar = int.from_bytes(malleable[112:144], 'little')
        assert scalar < order
        malleable[112:144] = (scalar + order).to_bytes(32, 'little')
        vectors['NoncanonicalSignature'] = bytes(malleable)
        output = '#pragma once\nnamespace UpdateVectors {\n'
        output += ''.join(array(name, data) for name, data in vectors.items())
        output += '}\n'
        (OUT / 'update_vectors.h').write_text(output, encoding='ascii')
    print('[PASS] OpenSSL CLI generated independent signed update vectors; temporary private keys removed')


if __name__ == '__main__':
    main()
