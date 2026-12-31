"""Build the isolated update verifier and test its signed manifest policy."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update'
OUT = WORK / 'host'
STAGED = WORK / 'crypto-src'
VENDOR = ROOT / 'build/vendor/dropbear-2025.89'
LTC = VENDOR / 'libtomcrypt/src'
COMPAT = ROOT / 'apps/ssh_service/crypto'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    run('python3', ROOT / 'sdk/build/prepare_update_crypto.py')
    run('python3', ROOT / 'tests/x86_64/generate_update_vectors.py')
    flags = ['-m64', '-std=c11', '-O2', '-Wall', '-Wextra', '-ffreestanding',
             '-fno-builtin', '-fno-pie', '-fno-pic', '-fno-stack-protector',
             '-mno-red-zone', '-mgeneral-regs-only', '-ffunction-sections',
             '-fdata-sections', '-fstack-usage', '-I'+str(COMPAT), '-I'+str(STAGED),
             '-I'+str(LTC/'headers'), '-I'+str(VENDOR/'libtommath')]
    objects = []
    for source, name in [(STAGED/'update_curve25519.c', 'update_curve25519.o'),
                         (LTC/'hashes/sha2/sha512.c', 'sha512.o')]:
        target = OUT / name
        run('gcc', *flags, '-c', source, '-o', target)
        objects.append(target)
    binary = OUT / 'update_manifest_test'
    run('g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-no-pie',
        '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections',
        '-I'+str(OUT), ROOT/'tests/x86_64/update_manifest_test.cpp', *objects, '-o', binary)
    symbols = subprocess.check_output(['nm', str(binary)], text=True)
    for forbidden in ('dropbear_ed25519_make_key', 'dropbear_ed25519_sign',
                      'dropbear_curve25519_scalarmult', 'genrandom'):
        if forbidden in symbols:
            raise RuntimeError('Unexpected signing/key generation symbol: ' + forbidden)
    print('[PASS] Verify-only link excludes signing, random key generation and X25519', flush=True)
    run(binary)


if __name__ == '__main__':
    main()
