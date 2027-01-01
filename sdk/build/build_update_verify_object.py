"""Produce a freestanding verify-only relocatable object for acceptance.

The final kernel need not enable global section garbage collection. Instead
ld -r discards unreferenced signing and key generation within this object.
"""
from pathlib import Path
import subprocess
import argparse

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update'
OUT = WORK / 'kernel/security'
HOST = WORK / 'host'
STAGED = WORK / 'crypto-src'
VENDOR = ROOT / 'build/vendor/dropbear-2025.89'
LTC = VENDOR / 'libtomcrypt/src'
COMPAT = ROOT / 'apps/ssh_service/crypto'


def run(*args):
    subprocess.run([str(a) for a in args], cwd=ROOT, check=True)


def main():
    global OUT
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel-dir', choices=('kernel', 'storage-kernel', 'execution-kernel'), default='kernel')
    args = parser.parse_args()
    OUT = WORK / args.kernel_dir / 'security'
    OUT.mkdir(parents=True, exist_ok=True)
    run('python3', 'sdk/build/prepare_update_crypto.py')
    flags = ['-m64', '-std=c11', '-O2', '-Wall', '-Wextra', '-ffreestanding',
             '-fno-builtin', '-fno-pie', '-fno-pic', '-fno-stack-protector',
             '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
             '-mno-red-zone', '-mgeneral-regs-only', '-ffunction-sections',
             '-fdata-sections', '-fstack-usage', '-I'+str(COMPAT), '-I'+str(STAGED),
             '-I'+str(LTC/'headers'), '-I'+str(VENDOR/'libtommath')]
    objects = []
    for source, name in [(STAGED/'update_curve25519.c', 'curve.o'),
                         (LTC/'hashes/sha2/sha512.c', 'sha512.o')]:
        target = OUT / name
        run('gcc', *flags, '-c', source, '-o', target)
        objects.append(target)
    combined = OUT / 'update_verify_only.o'
    run('ld', '-m', 'elf_x86_64', '-r', '--gc-sections',
        '-u', 'yuanxiangos_update_ed25519_verify', '-o', combined, *objects)
    # Relocatable section GC can retain unreferenced undefined symbol-table
    # entries even after their referring sections have been discarded.
    # Strip unused symbols, then validate both symbols and relocations.
    run('objcopy', '--strip-unneeded', combined)
    relocations = subprocess.check_output(['readelf', '-rW', str(combined)], text=True)
    if 'genrandom' in relocations:
        raise RuntimeError('Random key generation relocation retained')
    symbols = subprocess.check_output(['nm', str(combined)], text=True)
    for forbidden in ('dropbear_ed25519_make_key', 'dropbear_ed25519_sign',
                      'dropbear_curve25519_scalarmult', 'genrandom'):
        if forbidden in symbols:
            raise RuntimeError('Forbidden crypto symbol: ' + forbidden)
    undefined = subprocess.check_output(['nm', '-u', str(combined)], text=True)
    unresolved = {line.split()[-1] for line in undefined.splitlines() if line.strip()}
    if unresolved - {'memcpy', 'memset', 'memmove', 'memcmp'}:
        raise RuntimeError('Unexpected runtime dependency: ' + str(unresolved))
    if not (HOST/'update_vectors.h').is_file():
        run('python3', 'tests/x86_64/generate_update_vectors.py')
    print('[PASS] Freestanding verify-only object; no key generation or signing dependency')


if __name__ == '__main__':
    main()
