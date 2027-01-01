"""Exercise real E1000 and VirtIO-net INTx faults in disposable QEMU guests."""
import argparse
import socket
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/netirq-intx-pic'


def run_case(qemu, mode, fault):
    work = WORK / ('fault-' + fault)
    image = work / (mode + '.iso')
    assert image.is_file(), image
    serial = work / (mode + '-fault.log')
    serial.write_bytes(b'')
    with socket.socket() as listener:
        listener.bind(('127.0.0.1', 0))
        port = listener.getsockname()[1]
    command = [str(qemu), '-machine', 'pc', '-cpu', 'max', '-m', '512',
               '-smp', '1', '-cdrom', str(image), '-boot', 'd',
               '-display', 'none', '-monitor', 'none', '-no-reboot',
               '-no-shutdown', '-serial', 'file:' + str(serial),
               '-netdev', 'user,id=net0,hostfwd=tcp:127.0.0.1:' + str(port) + '-:22',
               '-device', 'virtio-net-pci-non-transitional,netdev=net0' if fault == 'virtio-loss' else 'e1000,netdev=net0']
    if mode == 'headless':
        command += ['-vga', 'none']
    virtio = fault == 'virtio-loss'
    loss = fault in ('loss', 'virtio-loss')
    irq_prefix = '[VIRTIO-NET-IRQ]' if virtio else '[E1000-IRQ]'
    fault_prefix = '[VIRTIO-NET-IRQ-FAULT]' if virtio else '[NETIRQ-FAULT]'
    normal = [irq_prefix + ' INTX RX ACTIVE',
              irq_prefix + ' HARDWARE RX DELIVERY PASS',
              irq_prefix + ' DEFERRED RX AND IDLE SCAN SUPPRESSION PASS']
    if virtio:
        armed = fault_prefix + ' RX NOTIFICATION SUPPRESSED'
    elif loss:
        armed = fault_prefix + ' RX NOTIFICATION MASKED'
    else:
        armed = fault_prefix + ' LEVEL SOURCE ASSERTED'
    reason = (irq_prefix + ' RX WATCHDOG MISS LIMIT REACHED' if loss else
              {'unclaimed': '[E1000-IRQ] UNCLAIMED STORM QUARANTINED',
               'claimed': '[E1000-IRQ] DISPATCH BUDGET QUARANTINED'}[fault])
    fallback = irq_prefix + ' POLLING FALLBACK'
    recovered = fault_prefix + ' POST FALLBACK RX PASS'
    required = normal + [armed, reason, fallback, recovered,
                         '[LWIP] IPv4 address=10.0.2.15',
                         '[RUNTIME] READY ' + mode.upper(),
                         '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    if not loss:
        required += ['[NETIRQ-FAULT] STORM ISOLATION PASS']
    if virtio:
        required += ['[VIRTIO-NET] MODERN PCI READY',
                     '[VIRTIO-NET] Platform DMA and SplitQueue ACTIVE']
    attempts = 0
    completed = 0
    with (work / (mode + '-fault.stderr.log')).open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                text = serial.read_text(errors='replace')
                assert process.poll() is None, 'Guest exited: ' + str(serial)
                assert '[NETIRQ-FAULT] STORM ISOLATION FAIL' not in text, str(serial)
                assert irq_prefix + ' ROUTE REJECTED' not in text, str(serial)
                assert irq_prefix + ' INTERRUPT DISABLE FAILED' not in text, str(serial)
                if virtio:
                    assert '[E1000] 82540EM READY' not in text, str(serial)
                    assert '[VIRTIO-NET-IRQ] SHARED ROUTE QUARANTINED' not in text, str(serial)
                if armed in text and '[LWIP] IPv4 address=' in text:
                    # Generate actual incoming frames through QEMU SLIRP.
                    # Port 22 intentionally has no authorized SSH service.
                    # TCP SYN/RST and ARP traffic still exercise guest DMA.
                    attempts += 1
                    with socket.socket() as client:
                        client.settimeout(0.5)
                        try:
                            client.connect(('127.0.0.1', port))
                            client.sendall(b'YuanxiangOS IRQ fault acceptance\r\n')
                            client.recv(128)
                            completed += 1
                        except OSError:
                            pass
                if all(marker in text for marker in required):
                    break
                time.sleep(0.15)
            else:
                missing = [marker for marker in required if marker not in text]
                raise RuntimeError(f'{mode}/{fault}: missing={missing}; attempts={attempts}; log={serial}')
            text = serial.read_text(errors='replace')
            sequence = normal + [armed, reason]
            if not loss:
                sequence += ['[NETIRQ-FAULT] STORM ISOLATION PASS']
            sequence += [fallback, recovered]
            position = -1
            for marker in sequence:
                assert text.count(marker) == 1, (marker, serial)
                current = text.index(marker)
                assert current > position, (marker, serial)
                position = current
            if loss:
                miss = fault_prefix + ' REAL RX WATCHDOG MISS'
                assert text.count(miss) == 3, str(serial)
                assert text.index(armed) < text.index(miss) < text.rindex(miss) < text.index(reason)
                assert 'STORM QUARANTINED' not in text
                assert 'DISPATCH BUDGET QUARANTINED' not in text
            else:
                assert '[E1000-IRQ] RX WATCHDOG MISS LIMIT REACHED' not in text
            # Continue external traffic after recovery and ensure the guest
            # remains alive without re-entering the hardware IRQ mode.
            for _ in range(8):
                with socket.socket() as client:
                    client.settimeout(0.5)
                    try:
                        client.connect(('127.0.0.1', port))
                        client.sendall(b'Post recovery check\r\n')
                        client.recv(128)
                    except OSError:
                        pass
                time.sleep(0.1)
            assert process.poll() is None
            text = serial.read_text(errors='replace')
            assert text.count(fallback) == 1
            assert text.count(normal[0]) == 1
            assert '[RUNTIME-PROBE] FAIL' not in text
            assert '[NETIRQ-FAULT] STORM ISOLATION FAIL' not in text
            assert irq_prefix + ' INTERRUPT DISABLE FAILED' not in text
            if virtio:
                assert '[VIRTIO-NET-IRQ] SHARED ROUTE QUARANTINED' not in text
                assert '[E1000] 82540EM READY' not in text
                assert '[VIRTIO-NET] FAILED AND DMA RELEASED' not in text
                assert '[VIRTIO-NET] DMA resources quarantined' not in text
            if loss:
                assert text.count(fault_prefix + ' REAL RX WATCHDOG MISS') == 3
            print(f'[PASS] {mode}/{fault}: hardware fault, polling recovery, host TCP attempts={attempts}, completed exchanges={completed}', flush=True)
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
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--fault', choices=('loss', 'unclaimed', 'claimed', 'virtio-loss'), required=True)
    args = parser.parse_args()
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        run_case(args.qemu, mode, args.fault)


if __name__ == '__main__':
    main()
