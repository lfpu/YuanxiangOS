import json
import pathlib
import socket
import ssl
import struct
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build' / 'phase73-web-host'
CERT = ROOT / 'build' / 'phase73-tls' / 'fixtures' / 'server-cert.der'
LOGIN = (b'POST /api/login HTTP/1.1\r\n'
         b'Host: yuanxiangos-test.invalid\r\n'
         b'Content-Type: application/octet-stream\r\n'
         b'Content-Length: 1\r\n\r\nx')


def receive_response(tls):
    data = bytearray()
    while b'\r\n\r\n' not in data:
        chunk = tls.recv(512)
        assert chunk, 'Unexpected EOF in response headers'
        data.extend(chunk)
        assert len(data) <= 4608
    header, body = bytes(data).split(b'\r\n\r\n', 1)
    assert header.startswith(b'HTTP/1.1 200 OK\r\n'), header
    fields = dict(line.split(b': ', 1) for line in header.split(b'\r\n')[1:])
    assert fields[b'Connection'] == b'close'
    assert b'no-store' in fields[b'Cache-Control']
    length = int(fields[b'Content-Length'])
    assert 0 < length <= 4096
    while len(body) < length:
        chunk = tls.recv(length - len(body))
        assert chunk, 'Unexpected EOF in response body'
        body += chunk
    assert len(body) == length
    token = json.loads(body)['token']
    assert len(token) == 64 and len(bytes.fromhex(token)) == 32


def run_case(mode):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    context.maximum_version = ssl.TLSVersion.TLSv1_3
    context.load_verify_locations(cadata=ssl.DER_cert_to_PEM_cert(CERT.read_bytes()))
    assert context.verify_mode == ssl.CERT_REQUIRED
    assert context.check_hostname
    if mode == 'confirm-reset':
        # Use actual TCP rather than AF_UNIX to exercise abortive close.
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
            listener.bind(('127.0.0.1', 0))
            listener.listen(1)
            client = socket.create_connection(listener.getsockname(), timeout=5)
            server, _ = listener.accept()
    else:
        server, client = socket.socketpair()
    client.settimeout(12)
    process = None
    tls = None
    raw = None
    try:
        process = subprocess.Popen(
            [str(BUILD / 'tls_request_driver_test'), str(server.fileno()), mode, '500'],
            cwd=ROOT, pass_fds=(server.fileno(),),
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        server.close()
        tls = context.wrap_socket(client, server_hostname='yuanxiangos-test.invalid',
                                  suppress_ragged_eofs=False)
        assert tls.version() == 'TLSv1.3'
        assert tls.cipher()[0] == 'TLS_AES_128_GCM_SHA256'
        if mode == 'incomplete':
            tls.sendall(LOGIN[:-1])
        elif mode == 'pipeline':
            tls.sendall(LOGIN + LOGIN)
            response = tls.recv(512)
            assert response.startswith(b'HTTP/1.1 400 Bad Request'), response
        else:
            for offset in range(0, len(LOGIN), 17):
                tls.sendall(LOGIN[offset:offset + 17])
            receive_response(tls)
            if mode == 'normal':
                raw = tls.unwrap()
            elif mode == 'server-first':
                # Wait for the server's authenticated EOF before replying.
                assert tls.recv(1) == b'', 'Expected server close_notify'
                raw = tls.unwrap()
            elif mode in ('eof', 'confirm-eof'):
                raw = socket.socket(fileno=tls.detach())
                raw.shutdown(socket.SHUT_WR)
            elif mode == 'confirm-reset':
                raw = socket.socket(fileno=tls.detach())
                raw.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
                raw.close()
                raw = None
            elif mode in ('plaintext-alert', 'confirm-plaintext-alert'):
                raw = socket.socket(fileno=tls.detach())
                raw.sendall(bytes.fromhex('15030300020100'))
            elif mode in ('unexpected-data', 'confirm-unexpected-data'):
                tls.sendall(b'extra-application-data')
            elif mode not in ('timeout', 'confirm-timeout'):
                raise AssertionError(mode)
        output, _ = process.communicate(timeout=15)
        assert process.returncode == 0, output
        expected = 'delivery=committed sessions=1' if mode in ('normal', 'server-first') else 'delivery=revoked sessions=0'
        if mode == 'confirm-eof':
            expected = 'delivery=confirmed sessions=1'
            assert 'Pending token requires trusted explicit confirmation' in output, output
        assert expected in output, output
        assert 'heap remaining=0' in output, output
        print('[PASS]', mode)
        print(output.strip())
    finally:
        if raw is not None:
            raw.close()
        if tls is not None:
            tls.close()
        client.close()
        server.close()
        if process is not None and process.poll() is None:
            process.kill()
            process.communicate(timeout=5)


def main():
    print('Independent OpenSSL client:', ssl.OPENSSL_VERSION)
    modes = ('normal', 'server-first', 'eof', 'timeout', 'plaintext-alert', 'unexpected-data', 'incomplete', 'pipeline',
             'confirm-eof', 'confirm-timeout', 'confirm-plaintext-alert', 'confirm-unexpected-data', 'confirm-reset')
    for mode in modes:
        run_case(mode)
    print(f'TLS request driver interoperability: PASS {len(modes)}/{len(modes)}')


if __name__ == '__main__':
    main()
