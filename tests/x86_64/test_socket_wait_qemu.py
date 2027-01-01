import argparse
import socket
import subprocess
import threading
import time
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--qemu', default='C:/Program Files/qemu/qemu-system-x86_64.exe')
    parser.add_argument('--iso', type=Path, default=Path('build/socket-wait-client/desktop.iso'))
    parser.add_argument('--nic', choices=('e1000', 'virtio-net-pci-non-transitional'), default='e1000')
    parser.add_argument('--timeout', type=int, default=120)
    parser.add_argument('--require-peer', action='store_true')
    args = parser.parse_args()
    log = args.iso.with_name(args.iso.stem + '-' + args.nic + '.log').resolve()
    if log.exists():
        log.unlink()
    required = (
        '[SOCKET-WAIT] RING3 CLOSE CANCELLATION AND RECLAIM PASS',
        '[NET-PROBE] RNG SYSCALL PASS',
        '[NET-PROBE] CPL3 SOCKET WAIT COPY STALE HANDLE PASS',
        '[NET-PROBE-RUNNER] PASS',
    )
    if args.require_peer:
        required += ('[NET-PROBE] SOCKET PEER ABI PASS',)
    stop = threading.Event()
    errors = []
    payloads = []
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        listener.bind(('127.0.0.1', 18081))
        listener.listen(4)
        listener.settimeout(0.2)

        def echo():
            try:
                while not stop.is_set():
                    try:
                        conn, _ = listener.accept()
                    except socket.timeout:
                        continue
                    with conn:
                        conn.settimeout(0.2)
                        data = bytearray()
                        while not stop.is_set():
                            try:
                                chunk = conn.recv(4096)
                            except socket.timeout:
                                # QEMU guestfwd may establish the host connection
                                # before the guest has completed boot and DHCP.
                                continue
                            except ConnectionResetError:
                                # Guest SocketClose uses tcp_abort by design.
                                break
                            if not chunk:
                                break
                            data.extend(chunk)
                            conn.sendall(chunk)
                        if data:
                            payloads.append(bytes(data))
            except OSError as exc:
                if not stop.is_set():
                    errors.append(str(exc))

        worker = threading.Thread(target=echo, daemon=True)
        worker.start()
        command = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1', '-cdrom', str(args.iso.resolve()), '-boot', 'd', '-display', 'none', '-monitor', 'none', '-serial', 'file:' + str(log), '-no-reboot', '-netdev', 'user,id=n0,net=192.0.2.0/24,host=192.0.2.1,dhcpstart=192.0.2.15,restrict=on,guestfwd=tcp:192.0.2.2:18081-tcp:127.0.0.1:18081', '-device', args.nic + ',netdev=n0']
        process = None
        passed = False
        text = ''
        try:
            print(f'START: {args.iso.name}/{args.nic}, log={log}', flush=True)
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.DEVNULL,
                                       stderr=subprocess.DEVNULL)
            deadline = time.monotonic() + args.timeout
            while time.monotonic() < deadline:
                if log.exists():
                    text = log.read_text(encoding='utf-8', errors='replace')
                if '[SOCKET-WAIT] LIFECYCLE FAILED' in text or '[SOCKET-WAIT] INTEGRATION TEST FAILED' in text or '[NET-PROBE-RUNNER] FAIL' in text:
                    break
                if all(marker in text for marker in required):
                    passed = True
                    print('Guest acceptance markers complete; stopping QEMU', flush=True)
                    break
                if process.poll() is not None or errors:
                    break
                time.sleep(0.1)
        finally:
            if process is not None and process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
            stop.set()
            worker.join(timeout=6)
    if log.exists():
        text = log.read_text(encoding='utf-8', errors='replace')
    print(text[-12000:])
    missing = [marker for marker in required if marker not in text]
    if not passed or missing or errors or b'YuanxiangOS Ring3 network probe' not in payloads:
        raise SystemExit(f'FAIL: missing={missing}, echo_errors={errors}, payloads={payloads!r}, log={log}')
    print(f'PASS: Socket wait lifecycle and TCP echo ({args.nic}), log={log}')


if __name__ == '__main__':
    main()
