"""Rebuild real wolfSSL/OpenSSL request-driver interoperability acceptance."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-web-host'
TLS = ROOT / 'build/phase73-tls'
SOURCE = ROOT / 'apps/web_management/tls'
WEB = SOURCE.parent
VENDOR = ROOT / 'build/vendor/wolfssl-5.9.6'
TESTS = ROOT / 'tests/x86_64'


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    run('make', '-C', SOURCE, '-j4', 'all', 'protocol')
    run('gcc', '-std=c11', '-D_POSIX_C_SOURCE=200809L', '-O2', '-Wall', '-Wextra', '-Werror', '-c',
        TESTS / 'tls_host_monotonic.c', '-o', WORK / 'host_monotonic.o')
    names = ('sha256 random memory aes hmac wc_port ecc asn coding sp_int sp_c32 hash wolfmath kdf wc_encrypt pwdbased protocol-ssl protocol-internal protocol-tls protocol-tls13 protocol-wolfio protocol-keys').split()
    objects = [TLS / 'objects' / (name + '.o') for name in names]
    objects += [TLS / 'host_clock.o', TLS / 'host_string_runtime.o', TLS / 'objects/time_runtime.o', WORK / 'host_monotonic.o']
    run('g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-no-pie',
        '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections', '-DWOLFSSL_USER_SETTINGS',
        '-U__unix__', '-U__unix', '-Uunix', '-U__linux__', '-U__linux', '-Ulinux',
        '-I' + str(SOURCE), '-I' + str(VENDOR), '-I' + str(ROOT / 'sdk/include'),
        TESTS / 'tls_request_driver_test.cpp', SOURCE / 'connection.cpp', SOURCE / 'connection_driver.cpp',
        SOURCE / 'request_driver.cpp', WEB / 'request_parser.cpp', WEB / 'request_dispatch.cpp',
        WEB / 'response.cpp', WEB / 'status_json.cpp', *objects, '-o', WORK / 'tls_request_driver_test')
    run('python3', TESTS / 'test_tls_request_driver.py')


if __name__ == '__main__':
    main()
