"""Stage the pinned local Dropbear verifier in an isolated update directory.

No downloads, no changes to upstream or the existing SSH crypto build.
The appended adapter uses upstream curve operations to validate subgroup
membership. Key generation and signing sections are discarded at link time.
"""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
VENDOR = ROOT / 'build/vendor/dropbear-2025.89'
OUT = ROOT / 'build/phase74-update/crypto-src'
COMMIT = '179de98f7b9584a309ffc48e39c61da940760740'

ADAPTER = r'''
/* YuanxiangOS update verifier adapter. Upstream algorithm unchanged. */
static int yuanxiangos_update_prime_order(const unsigned char point[32]) {
    gf p[4], q[4];
    unsigned char order[32], result[32];
    unsigned char identity[32] = {1};
    unsigned char encoded[32];
    unsigned int i;
    if (unpackneg(q, point)) return 0;
    /* unpackneg returns the negative Edwards point. Restore its sign
       before checking the canonical encoding and negative zero. */
    Z(q[0], gf0, q[0]);
    Z(q[3], gf0, q[3]);
    pack(encoded, q);
    if (crypto_verify_32(encoded, point)) return 0;
    if (!crypto_verify_32(encoded, identity)) return 0;
    for (i = 0; i < 32; ++i) order[i] = (unsigned char)L[i];
    scalarmult(p, q, order);
    pack(result, p);
    return crypto_verify_32(result, identity) == 0;
}

int yuanxiangos_update_ed25519_verify(const unsigned char* key,
                                  const unsigned char* message,
                                  unsigned long length,
                                  const unsigned char* signature) {
    if (!key || !message || !signature || length != 80) return 0;
    if (!yuanxiangos_update_prime_order(key)) return 0;
    if (!yuanxiangos_update_prime_order(signature)) return 0;
    return dropbear_ed25519_verify(message, length, signature, 64, key) == 0;
}
'''


def main():
    revision = subprocess.check_output(['git', '-C', str(VENDOR), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != COMMIT:
        raise RuntimeError('Unexpected Dropbear revision: ' + revision)
    if subprocess.check_output(['git', '-C', str(VENDOR), 'status', '--porcelain', '--untracked-files=no'], text=True).strip():
        raise RuntimeError('Modified upstream source rejected')
    OUT.mkdir(parents=True, exist_ok=True)
    source = (VENDOR / 'src/curve25519.c').read_text(encoding='utf-8')
    (OUT / 'update_curve25519.c').write_text(source + '\n' + ADAPTER, encoding='utf-8')
    for name in ('curve25519.h', 'dbrandom.h', 'dbmalloc.h'):
        shutil.copyfile(VENDOR / 'src' / name, OUT / name)
    shutil.copyfile(VENDOR / 'LICENSE', OUT / 'DROPBEAR_LICENSE.txt')
    shutil.copyfile(VENDOR / 'libtomcrypt/LICENSE', OUT / 'LIBTOMCRYPT_LICENSE.txt')
    print('[PASS] Pinned update verifier source staged with subgroup validation and license notices')


if __name__ == '__main__':
    main()
