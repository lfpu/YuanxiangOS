import ssl
import socket
import subprocess
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build' / 'phase73-tls'
FIXTURES = BUILD / 'fixtures'


def check_environment():
    assert ssl.HAS_TLSv1_3, 'TLS 1.3 unavailable'
    assert hasattr(ssl.SSLContext, 'wrap_bio')
    certificate = FIXTURES / 'server-cert.der'
    private_key = FIXTURES / 'server-key.der'
    assert certificate.is_file()
    assert private_key.is_file()
    print('[PASS] Independent OpenSSL client:', ssl.OPENSSL_VERSION)
    print('[PASS] TLS 1.3, MemoryBIO and isolated DER fixtures available')


def run_case(mode, budget=1500):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    context.maximum_version = ssl.TLSVersion.TLSv1_3
    context.load_verify_locations(cadata=ssl.DER_cert_to_PEM_cert(
        (FIXTURES / 'server-cert.der').read_bytes()))
    assert context.verify_mode == ssl.CERT_REQUIRED
    assert context.check_hostname
    server, client = socket.socketpair()
    client.settimeout(12)
    process = None
    tls = None
    try:
        process = subprocess.Popen(
            [str(BUILD / 'interop_test'), str(server.fileno()), mode, str(budget)],
            cwd=ROOT, pass_fds=(server.fileno(),),
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        server.close()
        tls = context.wrap_socket(client, server_hostname='yuanxiangos-test.invalid',
                                  suppress_ragged_eofs=False)
        assert tls.version() == 'TLSv1.3'
        assert tls.cipher()[0] == 'TLS_AES_128_GCM_SHA256'
        tls.sendall(b'yuanxiangos-tls-ping')
        response = bytearray()
        while len(response) < len(b'yuanxiangos-tls-pong'):
            data = tls.recv(len(b'yuanxiangos-tls-pong') - len(response))
            assert data, 'Unexpected EOF during encrypted response'
            response.extend(data)
        assert response == b'yuanxiangos-tls-pong'
        if mode == 'normal':
            raw = tls.unwrap()
            raw.close()
        elif mode == 'eof':
            raw = socket.socket(fileno=tls.detach())
            raw.shutdown(socket.SHUT_WR)
            raw.close()
        elif mode == 'plaintext-alert':
            raw = socket.socket(fileno=tls.detach())
            # Inject an unauthenticated TLS alert after encrypted exchange.
            raw.sendall(bytes.fromhex('15030300020100'))
            output, _ = process.communicate(timeout=15)
            raw.close()
            assert process.returncode == 0, output
            assert 'close=rejected' in output, output
            assert 'heap remaining=0' in output, output
            print('[PASS]', mode)
            print(output.strip())
            return
        elif mode == 'unexpected-data':
            # Authenticated application bytes are still unexpected once
            # the single-request connection enters its closing phase.
            tls.sendall(b'extra-application-data')
        elif mode != 'timeout':
            raise AssertionError('Unknown test mode: ' + mode)
        output, _ = process.communicate(timeout=15)
        assert process.returncode == 0, output
        assert 'handshake + exchange' in output, output
        assert 'heap remaining=0' in output, output
        expected_close = 'authenticated' if mode == 'normal' else 'rejected'
        assert 'close=' + expected_close in output, output
        print('[PASS]', mode)
        print(output.strip())
    finally:
        if tls is not None:
            tls.close()
        client.close()
        server.close()
        if process is not None and process.poll() is None:
            process.kill()
            process.communicate(timeout=5)


def main():
    check_environment()
    run_case('normal')
    run_case('eof')
    run_case('timeout')
    run_case('plaintext-alert')
    run_case('unexpected-data')
    print('TLS interoperability: PASS 5/5')


if __name__ == '__main__':
    main()
