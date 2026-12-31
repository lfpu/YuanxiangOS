"""Capture the actual static boot presentation without delaying guest startup."""
import argparse
import socket
import subprocess
import tempfile
import time
from pathlib import Path
from PIL import Image
import test_apic_input_qemu as gui


def matches_boot(image):
    width, height = image.size
    background = (23, 30, 27)
    if image.getpixel((width // 4, height // 4)) != background:
        return False
    if image.getpixel((width // 2, height // 2)) != background:
        return False
    size = min(256, width // 3, height // 3)
    if size < 64:
        return False
    jade = image.getpixel((width // 2, height // 2 - size // 3))
    return all(abs(a - b) <= 12 for a, b in zip(jade, (151, 177, 159)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--work', required=True, type=Path)
    args = parser.parse_args()
    work = args.work.resolve()
    image = work / 'desktop.iso'
    assert image.is_file()
    directory = Path(tempfile.mkdtemp(prefix='boot-visual-', dir=work))
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
    ppm = directory / 'frame.ppm'
    with socket.socket() as listener:
        listener.bind(('127.0.0.1', 0))
        port = listener.getsockname()[1]
    command = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-serial', 'file:' + str(serial), '-nic', 'none', '-no-reboot',
               '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off']
    print('Evidence:', directory, flush=True)
    with (directory / 'stderr.log').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 15
            while True:
                try:
                    connection = socket.create_connection(('127.0.0.1', port), timeout=2)
                    break
                except OSError:
                    if process.poll() is not None or time.monotonic() >= deadline:
                        raise
                    time.sleep(0.05)
            captured = False
            with connection:
                connection.settimeout(15)
                qmp = gui.Qmp(connection)
                try:
                    deadline = time.monotonic() + 60
                    while time.monotonic() < deadline and process.poll() is None:
                        qmp.execute('screendump', {'filename': str(ppm)})
                        with Image.open(ppm) as frame:
                            rgb = frame.convert('RGB')
                        if matches_boot(rgb):
                            rgb.save(directory / 'jade-boot.png')
                            captured = True
                            break
                        if '[RUNTIME] READY DESKTOP' in serial.read_text(errors='replace'):
                            break
                        time.sleep(0.02)
                    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
                    assert captured, 'Static boot frame was not captured before desktop handoff'
                    print('PASS: actual Jade Bi static boot frame and normal desktop handoff', flush=True)
                finally:
                    qmp.close()
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
            if ppm.exists():
                ppm.unlink()


if __name__ == '__main__':
    main()
