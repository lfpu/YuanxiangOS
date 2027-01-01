import hashlib
import struct
from pathlib import Path

# Deterministic public fixtures for testing only; never used as session keys.
def ssh_string(data):
    return struct.pack('!I', len(data)) + data


def mpint(data):
    data = data.lstrip(bytes(1))
    if data and data[0] & 128:
        data = bytes(1) + data
    return ssh_string(data)


def main():
    vc = b'SSH-2.0-TestClient'
    vs = b'SSH-2.0-YuanxiangOS'
    ic = bytes((20,)) + bytes(range(16))
    iss = bytes((20,)) + bytes(range(16, 32))
    host = ssh_string(b'ssh-ed25519') + ssh_string(bytes(range(32)))
    qc = bytes(range(32, 64))
    qs = bytes(range(64, 96))
    secret = bytes.fromhex('0080') + bytes(range(1, 31))
    encoded = mpint(secret)
    exchange = hashlib.sha256(b''.join(map(ssh_string, (vc, vs, ic, iss, host, qc, qs))) + encoded).digest()

    def derive(letter, session):
        first = hashlib.sha256(encoded + exchange + letter + session).digest()
        second = hashlib.sha256(encoded + exchange + first).digest()
        return first + second

    vectors = {'vc': vc, 'vs': vs, 'ic': ic, 'iss': iss, 'host': host, 'qc': qc, 'qs': qs, 'secret': secret, 'exchange': exchange, 'c2s': derive(b'C', exchange), 's2c': derive(b'D', exchange), 'prior_session': bytes(range(32)), 'rekey_c2s': derive(b'C', bytes(range(32))), 'rekey_s2c': derive(b'D', bytes(range(32)))}
    root = Path(__file__).resolve().parents[3]
    target = root / 'build/ssh-crypto-src/kex_vectors.h'
    lines = ['#ifndef YUANXIANGOS_KEX_TEST_VECTORS_H', '#define YUANXIANGOS_KEX_TEST_VECTORS_H', '// Generated independent hashlib reference fixtures. TEST ONLY.']
    for name, value in vectors.items():
        lines.append('static const unsigned char ' + name + '[] = {' + ','.join(str(x) for x in value) + '};')
    lines.append('#endif')
    target.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print('[PASS] Independent SSH exchange hash and key derivation reference vectors generated')


if __name__ == '__main__':
    main()
