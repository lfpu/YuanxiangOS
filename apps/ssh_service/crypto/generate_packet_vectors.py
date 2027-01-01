from pathlib import Path
import struct
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms
from cryptography.hazmat.primitives.poly1305 import Poly1305

# Public deterministic test fixtures only.
def crypt(key, sequence, counter, data):
    nonce = struct.pack('<Q', counter) + struct.pack('>Q', sequence)
    encryptor = Cipher(algorithms.ChaCha20(key, nonce), mode=None).encryptor()
    return encryptor.update(data) + encryptor.finalize()


def packet(key, sequence, payload):
    padding = 8 - ((len(payload) + 1) % 8)
    if padding < 4:
        padding += 8
    body = bytes((padding,)) + payload + bytes(range(1, padding + 1))
    header = crypt(key[32:], sequence, 0, struct.pack('!I', len(body)))
    ciphertext = header + crypt(key[:32], sequence, 1, body)
    poly_key = crypt(key[:32], sequence, 0, bytes(32))
    return ciphertext + Poly1305.generate_tag(poly_key, ciphertext)


def main():
    key = bytes(range(64))
    payload = bytes((94, 0, 0, 0, 1, 0, 0, 0, 3)) + b'abc'
    sequence = 7
    vectors = {'packet_key': key, 'packet_payload': payload, 'packet_first': packet(key, sequence, payload), 'packet_second': packet(key, sequence + 1, payload)}
    target = Path(__file__).resolve().parents[3] / 'build/ssh-crypto-src/packet_vectors.h'
    lines = ['#ifndef YUANXIANGOS_PACKET_TEST_VECTORS_H', '#define YUANXIANGOS_PACKET_TEST_VECTORS_H', '// Independent reference fixtures. TEST ONLY.']
    for name, value in vectors.items():
        lines.append('static const unsigned char ' + name + '[] = {' + ','.join(map(str, value)) + '};')
    lines.append('#endif')
    target.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print('[PASS] Independent OpenSSH ChaCha20-Poly1305 packet vectors generated')


if __name__ == '__main__':
    main()
