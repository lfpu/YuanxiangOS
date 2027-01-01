"""Real Ring3 WebManagement HTTPS acceptance over QEMU loopback forwarding."""
import argparse
import base64
import hashlib
import http.client
import json
import re
import shutil
import socket
import ssl
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-web-fixture'
HOSTNAME = 'yuanxiangos-test.invalid'
CERT = ROOT / 'build/phase73-tls/fixtures/server-cert.der'
LISTEN = '[WEB-MANAGEMENT] FIXTURE LISTEN 8443'
PASS = '[WEB-MANAGEMENT-FIXTURE] PASS'
FAIL = '[WEB-MANAGEMENT-FIXTURE] FAIL'


def free_port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


def tls_context():
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    context.maximum_version = ssl.TLSVersion.TLSv1_3
    context.load_verify_locations(cadata=ssl.DER_cert_to_PEM_cert(CERT.read_bytes()))
    context.check_hostname = True
    context.verify_mode = ssl.CERT_REQUIRED
    return context


def request(context, port, method, path, expected, body=b'', token=None, before_handshake=None):
    headers = [f'{method} {path} HTTP/1.1', f'Host: {HOSTNAME}', 'Connection: close']
    if method == 'POST':
        headers.append(f'Content-Length: {len(body)}')
    if body:
        headers.append('Content-Type: application/octet-stream')
    if token is not None:
        headers.append('Authorization: Bearer ' + token)
    message = ('\r\n'.join(headers) + '\r\n\r\n').encode('ascii') + body
    with socket.create_connection(('127.0.0.1', port), timeout=30) as raw:
        if before_handshake is not None:
            before_handshake()
        with context.wrap_socket(raw, server_hostname=HOSTNAME, suppress_ragged_eofs=False) as tls:
            # TCG password verification is CPU-intensive. Keep the longer
            # diagnostic timeout restricted to login, not ordinary requests.
            tls.settimeout(90 if path == '/api/login' else 30)
            assert tls.version() == 'TLSv1.3'
            tls.sendall(message)
            response = http.client.HTTPResponse(tls)
            try:
                response.begin()
                assert response.status == expected, f'{method} {path}: expected {expected}, got {response.status}'
                lengths = response.headers.get_all('Content-Length')
                assert lengths and len(lengths) == 1
                length = int(lengths[0])
                assert 0 <= length <= 16384
                assert response.getheader('Connection', '').lower() == 'close'
                assert 'no-store' in response.getheader('Cache-Control', '')
                assert response.getheader('X-Content-Type-Options') == 'nosniff'
                assert response.getheader('X-Frame-Options') == 'DENY'
                payload = response.read(length)
                assert len(payload) == length
                csp = response.getheader('Content-Security-Policy', '')
                if method == 'GET' and path == '/' and expected == 200:
                    assert response.getheader('Content-Type') == 'text/html; charset=utf-8'
                    scripts = re.findall(rb'<script>(.*?)</script>', payload, re.S)
                    assert len(scripts) == 1
                    digest = base64.b64encode(hashlib.sha256(scripts[0]).digest()).decode('ascii')
                    assert "script-src 'sha256-" + digest + "'" in csp
                    assert "connect-src 'self'" in csp
                    assert "form-action 'none'" in csp
                    assert 'unsafe-inline' not in csp and 'unsafe-eval' not in csp
                    assert b'YuanxiangOS Server Manager' in payload
                    assert b'localStorage' not in payload and b'sessionStorage' not in payload
                else:
                    assert csp == "default-src 'none'; frame-ancestors 'none'"
            finally:
                response.close()
            # Login/logout transaction commits only after authenticated TLS shutdown.
            plain = tls.unwrap()
            plain.close()
    return payload


def wait_marker(process, serial, marker, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        text = serial.read_text(encoding='utf-8', errors='replace')
        if FAIL in text:
            raise AssertionError('Guest reported WebManagement fixture failure')
        if marker in text:
            return text
        if process.poll() is not None:
            raise RuntimeError('QEMU exited before ' + marker)
        time.sleep(0.2)
    raise TimeoutError('Missing guest marker: ' + marker)


def run(qemu, mode, firmware, virtio_net):
    label = mode + ('-uefi' if firmware else '-bios') + ('-virtio' if virtio_net else '-e1000')
    directory = WORK / 'qemu-tests' / label
    directory.mkdir(parents=True, exist_ok=True)
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
    password = (WORK / 'fixture-password.txt').read_text(encoding='ascii').strip().encode('ascii')
    assert len(password) == 48
    context = tls_context()
    port = free_port()
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(WORK / (mode + '.iso')), '-boot', 'd', '-display', 'none',
               '-monitor', 'none', '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown',
               '-netdev', f'user,id=net0,hostfwd=tcp:127.0.0.1:{port}-:8443',
               '-device', 'virtio-net-pci-non-transitional,netdev=net0' if virtio_net else 'e1000,netdev=net0']
    if mode == 'headless':
        command += ['-vga', 'none']
    if firmware:
        firmware = firmware.resolve()
        variables = directory / 'vars.fd'
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                    '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)]
    with (directory / 'stderr.log').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            wait_marker(process, serial, LISTEN, 75)
            print('[PASS]', label, 'Ring3 HTTPS listener ready', flush=True)
            def exchange(method, path, expected, body=b'', token=None):
                started = time.monotonic()
                result = request(context, port, method, path, expected, body, token)
                elapsed = time.monotonic() - started
                print('[PASS]', label, method, path, expected, f'{elapsed:.3f}s', flush=True)
                return result
            # Hold the first live TCP connection before ClientHello so the
            # guest can test actual foreign socket ownership deterministically.
            def ownership_gate():
                wait_marker(process, serial, '[WEB-OWNERSHIP] LIVE FOREIGN SOCKET PEER DENIED PASS', 4)
            assert request(context, port, 'GET', '/', 200,
                           before_handshake=ownership_gate).startswith(b'<!doctype html>')
            print('[PASS]', label, 'foreign SocketPeer denied; legitimate TLS connection preserved', flush=True)
            exchange('GET', '/api/status', 400)
            exchange('POST', '/api/login', 401, b'incorrect-fixture-password')
            token = json.loads(exchange('POST', '/api/login', 200, password))['token']
            assert re.fullmatch(r'[0-9a-f]{64}', token)
            status = json.loads(exchange('GET', '/api/status', 200, token=token))
            assert set(status) == {'memory', 'process_count', 'network', 'services'}
            memory = status['memory']
            assert memory['page_bytes'] == 4096
            assert 0 < memory['total_pages']
            assert 0 <= memory['free_pages'] <= memory['total_pages']
            assert status['process_count'] >= 1
            assert status['network'] == {'link_up': True}
            assert isinstance(status['services'], list)
            for service in status['services']:
                assert set(service) == {'id', 'name', 'state', 'configured', 'enabled'}
            assert json.loads(exchange('POST', '/api/logout', 200, token=token)) == {'result': 'logged_out'}
            exchange('GET', '/api/status', 401, token=token)
            # Reach the fixture's bounded 32-connection lifecycle limit.
            for index in range(25):
                assert request(context, port, 'GET', '/', 200) .startswith(b'<!doctype html>')
            print('[PASS]', label, '25 additional sequential TLS connections', flush=True)
            text = wait_marker(process, serial, PASS, 45)
            assert '[WEB-MANAGEMENT] FIXTURE LIFECYCLE PASS' in text
            assert '[WEB-OWNERSHIP] RING3 CONFIG TIME INSPECT CONTROL LISTEN DENIED PASS' in text
            assert '[WEB-OWNERSHIP] LEGITIMATE CONFIG PRESERVED AND PROBE REAPED PASS' in text
            assert text.count('[WEB-OWNERSHIP] LIVE FOREIGN SOCKET PEER DENIED PASS') == 1
            assert text.count('[WEB-MANAGEMENT] REQUEST COMPLETE') == 32
            assert text.count('[WEB-MANAGEMENT] REQUEST REJECTED') == 0
            assert text.count('[WEB-KDF] BEGIN') == 2
            assert text.count('[WEB-KDF] END') == 2
            assert '[RUNTIME] READY ' + mode.upper() in text
            if firmware:
                assert '[BOOT64] Firmware: UEFI x64' in text
            if virtio_net:
                assert '[VIRTIO-NET] MODERN PCI READY' in text
            else:
                assert '[E1000] 82540EM READY' in text
            assert FAIL not in text
            print('[PASS]', label, 'guest service lifecycle and supervisor cleanup', flush=True)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=10)
    print('[PASS]', label, 'real TLS acceptance complete', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--virtio-net', action='store_true')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    args = parser.parse_args()
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        run(args.qemu, mode, args.firmware, args.virtio_net)


if __name__ == '__main__':
    main()
