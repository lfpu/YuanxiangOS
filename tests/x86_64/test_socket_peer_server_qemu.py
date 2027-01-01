"""Ring3 inbound SocketPeer acceptance using isolated QEMU TCP forwarding."""
import argparse
import socket
import subprocess
import time
from pathlib import Path

PAYLOAD = b'YuanxiangOS inbound Ring3 test'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default='C:/Program Files/qemu/qemu-system-x86_64.exe')
    parser.add_argument('--iso', type=Path, required=True)
    parser.add_argument('--nic', choices=('e1000', 'virtio-net-pci-non-transitional'), default='e1000')
    parser.add_argument('--timeout', type=int, default=120)
    args = parser.parse_args()
    iso = args.iso.resolve()
    assert iso.is_file(), iso
    log = iso.with_name(iso.stem + '-peer-server-' + args.nic + '.log')
    stderr = log.with_suffix('.stderr.log')
    required = (
        '[NET-SERVER-PROBE] SOCKET PEER ABI PASS',
        '[NET-SERVER-PROBE] CPL3 LISTEN ACCEPT ECHO PASS',
        '[NET-PROBE-RUNNER] PASS',
    )
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as reservation:
        reservation.bind(('127.0.0.1', 0))
        port = reservation.getsockname()[1]
    command = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512',
               '-smp', '1', '-cdrom', str(iso), '-boot', 'd', '-display', 'none',
               '-monitor', 'none', '-serial', 'file:' + str(log), '-no-reboot',
               '-netdev', 'user,id=n0,net=192.0.2.0/24,host=192.0.2.1,dhcpstart=192.0.2.15,restrict=on,hostfwd=tcp:127.0.0.1:' + str(port) + '-192.0.2.15:18082',
               '-device', args.nic + ',netdev=n0']
    log.write_text('', encoding='utf-8')
    process = None
    deadline = time.monotonic() + args.timeout
    try:
        with stderr.open('wb') as errors:
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.DEVNULL, stderr=errors)
            while time.monotonic() < deadline:
                text = log.read_text(encoding='utf-8', errors='replace')
                if '[NET-PROBE-RUNNER] FAIL' in text or process.poll() is not None:
                    raise AssertionError(text[-8000:])
                if '[NET-SERVER-PROBE] LISTEN 18082' in text:
                    break
                time.sleep(0.1)
            else:
                raise TimeoutError('Guest listener startup timeout')
            with socket.create_connection(('127.0.0.1', port), timeout=10) as client:
                client.settimeout(10)
                client.sendall(PAYLOAD)
                received = bytearray()
                while len(received) < len(PAYLOAD):
                    chunk = client.recv(len(PAYLOAD) - len(received))
                    assert chunk, 'Unexpected EOF during echo'
                    received.extend(chunk)
                assert bytes(received) == PAYLOAD
                client.shutdown(socket.SHUT_WR)
                while time.monotonic() < deadline:
                    text = log.read_text(encoding='utf-8', errors='replace')
                    if '[NET-PROBE-RUNNER] FAIL' in text:
                        raise AssertionError(text[-8000:])
                    if all(marker in text for marker in required):
                        print('[PASS] SocketPeer inbound:', iso.name, args.nic)
                        print(text[-4000:])
                        return
                    if process.poll() is not None:
                        raise AssertionError('QEMU exited before acceptance')
                    time.sleep(0.1)
                raise TimeoutError('Missing acceptance markers: ' + repr([m for m in required if m not in text]))
    finally:
        if process is not None and process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)


if __name__ == '__main__':
    main()
