"""Build and run isolated TLS server-context host acceptance."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-web-host'
TLS = ROOT / 'build/phase73-tls'
SOURCE = ROOT / 'apps/web_management/tls'
VENDOR = ROOT / 'build/vendor/wolfssl-5.9.6'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    key = WORK / 'mismatched-key.der'
    if not key.exists():
        run('openssl', 'ecparam', '-name', 'prime256v1', '-genkey', '-noout', '-outform', 'DER', '-out', key)
    key.chmod(0o600)
    run('make', '-C', SOURCE, '-j4', 'all', 'protocol')
    names = ('sha256 random memory aes hmac wc_port ecc asn coding sp_int sp_c32 hash wolfmath kdf wc_encrypt pwdbased protocol-ssl protocol-internal protocol-tls protocol-tls13 protocol-wolfio protocol-keys').split()
    objects = [TLS / 'objects' / (name + '.o') for name in names]
    objects += [TLS / 'host_clock.o', TLS / 'host_string_runtime.o', TLS / 'objects/time_runtime.o']
    run('g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-no-pie',
        '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections',
        '-DWOLFSSL_USER_SETTINGS', '-U__unix__', '-U__unix', '-Uunix', '-U__linux__', '-U__linux', '-Ulinux',
        '-I' + str(SOURCE), '-I' + str(VENDOR), '-I' + str(ROOT / 'sdk/include'),
        ROOT / 'tests/x86_64/tls_server_context_test.cpp', SOURCE / 'server_context.cpp',
        SOURCE / 'certificate_validity.cpp', *objects, '-o', WORK / 'tls_server_context_test')
    run(WORK / 'tls_server_context_test')


if __name__ == '__main__':
    main()
