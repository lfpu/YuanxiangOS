import hashlib
import struct
from pathlib import Path
from cryptography.hazmat.primitives.asymmetric import x25519, ed25519
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat


def ssh_string(data):
    return struct.pack('!I', len(data)) + data


def main():
    # Public deterministic test fixtures only. Never provision these keys.
    client = x25519.X25519PrivateKey.from_private_bytes(bytes(range(32)))
    ephemeral = bytes(range(32, 64))
    server = x25519.X25519PrivateKey.from_private_bytes(ephemeral)
    host_seed = bytes(range(64, 96))
    host = ed25519.Ed25519PrivateKey.from_private_bytes(host_seed)
    qc = client.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    qs = server.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    pk = host.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    vc = b'SSH-2.0-TestClient'
    vs = b'SSH-2.0-YuanxiangOS'
    ic = bytes((20,)) + bytes(range(16))
    iss = bytes((20,)) + bytes(range(16, 32))
    host_blob = ssh_string(b'ssh-ed25519') + ssh_string(pk)
    shared = server.exchange(client.public_key()).lstrip(bytes(1))
    if shared[0] & 128:
        shared = bytes(1) + shared
    k = ssh_string(shared)
    h = hashlib.sha256(b''.join(map(ssh_string, (vc, vs, ic, iss, host_blob, qc, qs))) + k).digest()
    sig = host.sign(h)
    host.public_key().verify(sig, h)
    sig_blob = ssh_string(b'ssh-ed25519') + ssh_string(sig)
    reply = bytes((31,)) + ssh_string(host_blob) + ssh_string(qs) + ssh_string(sig_blob)

    def derive(letter):
        first = hashlib.sha256(k + h + letter + h).digest()
        return first + hashlib.sha256(k + h + first).digest()

    vectors = dict(ex_vc=vc, ex_vs=vs, ex_ic=ic, ex_is=iss, ex_qc=qc, ex_ephemeral=ephemeral, ex_host_seed=host_seed, ex_host_public=pk, ex_hash=h, ex_reply=reply, ex_c2s=derive(b'C'), ex_s2c=derive(b'D'))
    target = Path(__file__).resolve().parents[3] / 'build/ssh-crypto-src/exchange_vectors.h'
    lines = ['#ifndef YUANXIANGOS_EXCHANGE_TEST_VECTORS_H', '#define YUANXIANGOS_EXCHANGE_TEST_VECTORS_H', '// Public test vectors only.']
    for name, value in vectors.items():
        lines.append('static const unsigned char ' + name + '[] = {' + ','.join(map(str, value)) + '};')
    lines.append('#endif')
    target.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print('[PASS] Independent X25519, Ed25519, exchange reply and session key vectors generated')


if __name__ == '__main__':
    main()
