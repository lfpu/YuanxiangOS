"""Build and sign independent executable update/recovery fixture payloads.

This fixture proves signed Ring3 execution, not full system Secure Boot.
Keys are ephemeral and independent of the earlier data-only fixture.
No private key is embedded or retained in generated artifacts.
"""
import hashlib
import os
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase74-update/execution'
SOURCE = ROOT / 'apps/update_execution_probe/probe.cpp'


def run(*args):
    subprocess.run([str(a) for a in args], cwd=ROOT, check=True)


def array(name, data):
    rows = [', '.join(f'0x{byte:02x}' for byte in data[i:i+16])
            for i in range(0, len(data), 16)]
    return f'inline constexpr unsigned char {name}[{len(data)}] = {{\n    ' + ',\n    '.join(rows) + '\n};\n'


def build(name, definition=None):
    obj = WORK / (name + '.o')
    elf = WORK / (name + '.elf')
    flags = ['-m64', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
             '-ffreestanding', '-fno-builtin', '-fno-pie', '-fno-pic',
             '-fno-exceptions', '-fno-rtti', '-fno-stack-protector',
             '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
             '-mno-red-zone', '-mgeneral-regs-only', '-mcmodel=large',
             '-I'+str(ROOT/'sdk/include')]
    if definition:
        flags.append('-D'+definition+'=1')
    run('g++', *flags, '-c', SOURCE, '-o', obj)
    run('ld', '-m', 'elf_x86_64', '-nostdlib', '-static', '--no-undefined',
        '--build-id=none', '-z', 'noexecstack', '-z', 'max-page-size=4096',
        '-T', ROOT/'sdk/linker/user_x86_64.ld', '-o', elf, obj)
    image = elf.read_bytes()
    if not 64 <= len(image) <= 65536:
        raise RuntimeError('Unexpected executable fixture size')
    return image


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    images = {
        'Confirmed': (build('confirmed', 'YUANXIANGOS_UPDATE_CONFIRMED_PROBE'), 41, 1),
        'Candidate': (build('candidate'), 42, 1),
        'Recovery': (build('recovery', 'YUANXIANGOS_UPDATE_RECOVERY_PROBE'), 43, 2),
    }
    assert len({hashlib.sha256(image).digest() for image, _, _ in images.values()}) == 3
    with tempfile.TemporaryDirectory(prefix='signing-', dir=WORK) as directory:
        temporary = Path(directory)
        os.chmod(temporary, 0o700)
        key = temporary / 'key.pem'
        run('openssl', 'genpkey', '-algorithm', 'ED25519', '-out', key)
        key.chmod(0o600)
        public = temporary / 'public.der'
        run('openssl', 'pkey', '-in', key, '-pubout', '-outform', 'DER', '-out', public)
        der = public.read_bytes()
        assert len(der) == 44 and der[:12] == bytes.fromhex('302a300506032b6570032100')
        trusted = der[12:]
        header = '#pragma once\nnamespace UpdateExecutionData {\n'
        header += array('TrustedKey', trusted)
        (WORK / 'trusted-public.bin').write_bytes(trusted)
        for name, (image, release, purpose) in images.items():
            manifest = struct.pack('<8sIIIIQQ32s8s', b'GRUPDAT1', 1, 1, purpose, 0,
                                   release, len(image), hashlib.sha256(image).digest(), bytes(8))
            message = temporary / 'manifest.bin'
            signature = temporary / 'signature.bin'
            message.write_bytes(manifest)
            run('openssl', 'pkeyutl', '-sign', '-rawin', '-inkey', key,
                '-in', message, '-out', signature)
            run('openssl', 'pkeyutl', '-verify', '-rawin', '-pubin', '-keyform', 'DER',
                '-inkey', public, '-in', message, '-sigfile', signature)
            signed = signature.read_bytes()
            assert len(signed) == 64
            envelope = manifest + signed
            (WORK / (name.lower() + '.envelope')).write_bytes(envelope)
            header += array(name + 'Envelope', envelope)
            header += f'inline constexpr unsigned int {name}Bytes = {len(image)};\n'
            print('PASS:', name, 'release', release, 'bytes', len(image),
                  'sha256', hashlib.sha256(image).hexdigest(), flush=True)
        # Only the candidate delivery image is embedded in the supervisor.
        # Confirmed and recovery execution must obtain bytes from disk.
        header += array('CandidateImage', images['Candidate'][0])
        header += '}\n'
        (WORK / 'update_execution_data.h').write_text(header, encoding='ascii')
    print('PASS: signed executable fixture payloads generated; no private key retained', flush=True)


if __name__ == '__main__':
    main()
