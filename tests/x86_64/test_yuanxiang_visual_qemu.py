"""Verify Yuanxiang theme switching with real QEMU pointer input."""
import argparse
import socket
import subprocess
import tempfile
import time
from pathlib import Path
from PIL import ImageChops, ImageStat
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    rice = gui.capture(qmp, 'rice-paper')
    width, height = rice.size
    assert width >= 1024 and height >= 600

    def move(x, y):
        for _ in range(max(width, height) // 60 + 8):
            qmp.move(-60, -60)
            time.sleep(0.035)
        while x or y:
            dx, dy = min(x, 60), min(y, 60)
            qmp.move(dx, dy)
            x -= dx
            y -= dy
            time.sleep(0.035)
        time.sleep(0.2)

    def click(name):
        for down in (True, False):
            qmp.execute('input-send-event', {'events': [
                {'type': 'btn', 'data': {'button': name, 'down': down}}]})
            time.sleep(0.15 if down else 0.5)

    def toggle():
        move(100, 150)
        click('right')
        move(150, 226)
        click('left')
        time.sleep(1)
        move(0, 0)

    toggle()
    ink = gui.capture(qmp, 'ink-night')
    region = (width // 3, 50, width * 2 // 3, height // 3)
    def brightness(image):
        return ImageStat.Stat(image.crop(region).convert('L')).mean[0]
    assert brightness(rice) > 180, brightness(rice)
    assert brightness(ink) < 100, brightness(ink)
    assert ImageChops.difference(rice.crop(region), ink.crop(region)).getbbox()
    toggle()
    restored = gui.capture(qmp, 'rice-paper-restored')
    assert not ImageChops.difference(rice.crop(region), restored.crop(region)).getbbox()
    assert process.poll() is None
    print('PASS: actual Rice Paper -> Ink Night -> Rice Paper, original wallpaper restoration and live desktop', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--work', required=True, type=Path)
    args = parser.parse_args()
    work = args.work.resolve()
    image = work / 'desktop.iso'
    assert image.is_file(), image
    directory = Path(tempfile.mkdtemp(prefix='visual-', dir=work))
    gui.WORK = directory
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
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
                    time.sleep(0.2)
            with connection:
                connection.settimeout(15)
                qmp = gui.Qmp(connection)
                try:
                    exercise(qmp, serial, process)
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


if __name__ == '__main__':
    main()
