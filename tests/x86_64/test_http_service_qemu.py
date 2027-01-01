"""Exercise the isolated Ring3 HTTP service using loopback-only QEMU forwarding."""
import argparse
import socket
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase72-http'


def free_port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


def exchange(port, fragments, delay=0.01):
    with socket.create_connection(('127.0.0.1', port), timeout=5) as sock:
        sock.settimeout(8)
        for fragment in fragments:
            sock.sendall(fragment)
            if delay:
                time.sleep(delay)
        response = bytearray()
        while True:
            try:
                chunk = sock.recv(1024)
            except (ConnectionAbortedError, ConnectionResetError):
                # Preserve any received bytes. Disabled-listener tests must
                # never discard an unexpected response before checking it.
                if response:
                    raise AssertionError('Connection aborted after response bytes: ' + repr(bytes(response)))
                raise
            if not chunk:
                break
            response.extend(chunk)
            assert len(response) <= 512, 'Response exceeds bounded HTTP buffer'
        return bytes(response)


def check(response, status, body=None, head=False):
    header, separator, received = response.partition(b'\r\n\r\n')
    assert separator, response
    assert header.startswith(('HTTP/1.1 ' + str(status) + ' ').encode()), response
    fields = {}
    for line in header.split(b'\r\n')[1:]:
        name, value = line.split(b':', 1)
        assert name.lower() not in fields, response
        fields[name.lower()] = value.strip()
    assert fields[b'connection'] == b'close', response
    assert fields[b'cache-control'] == b'no-store', response
    length = int(fields[b'content-length'])
    if head:
        assert received == b'', response
        assert length == len(body), response
    else:
        assert length == len(received), response
        if body is not None:
            assert received == body, response
    if status == 405:
        assert fields[b'allow'] == b'GET, HEAD', response


def health(port):
    check(exchange(port, [b'GET /health HTTP/1.1\r\nHost: yuanxiangos\r\n\r\n']), 200, b'ok\n')


def run_case(qemu, mode, policy, firmware=None, virtio_net=False, release_iso=None):
    directory = WORK / mode / policy
    if release_iso is not None:
        assert policy == 'default-off', 'Release ISO must retain default HTTP policy'
        directory = WORK / 'release-default-off' / mode
    directory.mkdir(parents=True, exist_ok=True)
    image = release_iso if release_iso is not None else directory / 'yuanxiangos.iso'
    assert image.is_file(), image
    label = (Path(firmware).stem if firmware else 'bios') + ('-virtio-net' if virtio_net else '-e1000')
    serial = directory / (label + '.log')
    serial.write_bytes(b'')
    port = free_port()
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1', '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none', '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown', '-netdev', 'user,id=net0,hostfwd=tcp:127.0.0.1:' + str(port) + '-:8080', '-device', 'e1000,netdev=net0']
    if virtio_net:
        command[command.index('e1000,netdev=net0')] = 'virtio-net-pci-non-transitional,netdev=net0'
    if mode == 'headless':
        command += ['-vga', 'none']
    if firmware:
        import shutil
        firmware = Path(firmware).resolve()
        vars_file = directory / (label + '-vars.fd')
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', vars_file)
        command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware), '-drive', 'if=pflash,format=raw,unit=1,file=' + str(vars_file)]
    with (directory / (label + '.stderr.log')).open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 60
            while time.monotonic() < deadline:
                assert process.poll() is None, 'QEMU exited early'
                text = serial.read_text(errors='replace')
                if '[RUNTIME] READY ' + mode.upper() in text and '[LWIP] IPv4 address=' in text and (not virtio_net or '[VIRTIO-NET] MODERN PCI READY' in text):
                    if policy != 'enabled' or '[HTTP-SERVICE] LISTENING 8080' in text:
                        break
                time.sleep(0.2)
            else:
                raise RuntimeError('HTTP runtime not ready: ' + str(serial))
            if policy != 'enabled':
                for _ in range(3):
                    try:
                        response = exchange(port, [b'GET /health HTTP/1.0\r\n\r\n'])
                    except (ConnectionResetError, ConnectionRefusedError, ConnectionAbortedError, BrokenPipeError):
                        response = b''
                    assert response == b'', response
                    assert process.poll() is None
                    time.sleep(0.2)
                assert '[HTTP-SERVICE] LISTENING 8080' not in serial.read_text(errors='replace')
                print('[PASS]', mode, policy, 'no listener or HTTP response', flush=True)
                return
            health(port)
            check(exchange(port, [b'GET /hea', b'lth HTTP/1.1\r', b'\nHost: yuanxiangos\r\n', b'\r\n']), 200, b'ok\n')
            check(exchange(port, [b'HEAD /health HTTP/1.1\r\nHost: yuanxiangos\r\n\r\n']), 200, b'ok\n', head=True)
            check(exchange(port, [b'GET / HTTP/1.0\r\n\r\n']), 200, b'YuanxiangOS HTTP service\n')
            for request in (b'/admin', b'/api/status', b'/api/services', b'/unknown'):
                check(exchange(port, [b'GET ' + request + b' HTTP/1.0\r\n\r\n']), 404)
            check(exchange(port, [b'POST / HTTP/1.0\r\n\r\n']), 405)
            check(exchange(port, [b'GET / HTTP/2.0\r\n\r\n']), 505)
            for request in (b'GET / HTTP/1.1\r\n\r\n', b'GET / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n', b'GET / HTTP/1.0\r\nContent-Length: 0\r\nContent-Length: 0\r\n\r\n', b'GET /../secret HTTP/1.0\r\n\r\n'):
                check(exchange(port, [request]), 400)
            check(exchange(port, [b'GET / HTTP/1.0\r\nX: ' + b'a' * 260 + b'\r\n\r\n']), 431)
            start = time.monotonic()
            check(exchange(port, [b'GET /health HTTP/1.1\r\nHost: yuanxiangos\r\n']), 408)
            assert time.monotonic() - start < 8
            for _ in range(32):
                health(port)
                time.sleep(0.15)
            assert process.poll() is None
            print('[PASS]', mode, policy, 'fragmentation, GET/HEAD, error responses, timeout, management isolation and repeated connections', flush=True)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--virtio-net', action='store_true')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--policy', choices=('enabled', 'default-off', 'conflict', 'all'), default='all')
    parser.add_argument('--release-iso', type=Path, help='Test the unmodified release ISO in its default Desktop boot mode')
    args = parser.parse_args()
    if args.release_iso is not None:
        if args.mode != 'desktop' or args.policy != 'default-off':
            parser.error('--release-iso requires --mode desktop --policy default-off')
        args.release_iso = args.release_iso.resolve()
        if not args.release_iso.is_file():
            parser.error('Release ISO does not exist')
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    policies = ('enabled', 'default-off', 'conflict') if args.policy == 'all' else (args.policy,)
    for mode in modes:
        for policy in policies:
            run_case(args.qemu, mode, policy, args.firmware, args.virtio_net, args.release_iso)


if __name__ == '__main__':
    main()
