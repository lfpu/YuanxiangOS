import struct
from pathlib import Path
from cryptography.hazmat.primitives.asymmetric import ed25519
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat


def string(data):
    return struct.pack('!I', len(data)) + data


def main():
    # Public deterministic test fixtures only. Never use these keys for deployment.
    private = ed25519.Ed25519PrivateKey.from_private_bytes(bytes(range(32)))
    public = private.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    session = bytes(range(32, 64))
    algorithm = b'ssh-ed25519'
    blob = string(algorithm) + string(public)
    prefix = bytes((50,)) + string(b'yuanxiangos') + string(b'ssh-connection') + string(b'publickey')
    unsigned = prefix + bytes((0,)) + string(algorithm) + string(blob)
    signed = prefix + bytes((1,)) + string(algorithm) + string(blob)
    signature = private.sign(string(session) + signed)
    request = signed + string(string(algorithm) + string(signature))
    order = 2**252 + 27742317777372353535851937790883648493
    noncanonical = signature[:32] + (int.from_bytes(signature[32:], 'little') + order).to_bytes(32, 'little')
    vectors = dict(auth_public=public, auth_session=session, auth_query=unsigned, auth_request=request, auth_noncanonical=signed + string(string(algorithm) + string(noncanonical)))
    target = Path(__file__).resolve().parents[3] / 'build/ssh-crypto-src/auth_vectors.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    lines = ['#ifndef YUANXIANGOS_AUTH_TEST_VECTORS_H', '#define YUANXIANGOS_AUTH_TEST_VECTORS_H', '// Public test fixtures only.']
    for name, value in vectors.items():
        lines.append('static const unsigned char ' + name + '[] = {' + ','.join(map(str, value)) + '};')
    lines.append('#endif')
    target.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print('[PASS] Independent RFC 4252 authentication vectors generated')


if __name__ == '__main__':
    main()
