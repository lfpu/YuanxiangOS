"""Observe native boot frames without pausing or delaying the guest."""
import argparse
import hashlib
import json
import socket
import subprocess
import tempfile
import time
from pathlib import Path
from PIL import Image
import test_apic_input_qemu as gui


def inspect_frame(image):
    width, height = image.size
    background = image.getpixel((width // 4, height // 4))
    ink = (23, 30, 27)
    if any(a > b for a, b in zip(background, ink)):
        return None
    corners = [(width // 5, height // 5), (width * 4 // 5, height // 5),
               (width // 5, height * 4 // 5), (width * 4 // 5, height * 4 // 5)]
    if any(image.getpixel(p) != background for p in corners):
        return None
    size = min(256, width // 3, height // 3)
    x = (width - size) // 2
    y = (height - size) // 2
    crop = image.crop((x, y, x + size, min(height, y + size + 70)))
    points = []
    peak = 0
    for py in range(crop.height):
        for px in range(crop.width):
            r, g, b = crop.getpixel((px, py))
            if g > background[1] + 8 and g > r + 3 and g > b + 3:
                points.append(py)
                peak = max(peak, g)
    return {'background': list(background), 'jade_pixels': len(points),
            'jade_center_y': sum(points) / len(points) if points else None,
            'jade_peak_green': peak,
            'jade_digest': hashlib.sha256(crop.tobytes()).hexdigest()}


def run_case(qemu_path, iso, evidence, cpu):
    serial = evidence / 'serial.log'
    serial.write_bytes(b'')
    ppm = evidence / 'frame.ppm'
    with socket.socket() as listener:
        listener.bind(('127.0.0.1', 0))
        port = listener.getsockname()[1]
    command = [qemu_path, '-machine', 'pc', '-cpu', cpu, '-m', '512', '-smp', '1',
               '-cdrom', str(iso), '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-serial', 'file:' + str(serial), '-nic', 'none', '-no-reboot',
               '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off']
    started = time.monotonic()
    frames = []
    boot_seen = None
    ready_seen = None
    with (evidence / 'stderr.log').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = started + 30
            while True:
                try:
                    connection = socket.create_connection(('127.0.0.1', port), timeout=2)
                    break
                except OSError:
                    if process.poll() is not None or time.monotonic() >= deadline:
                        raise
                    time.sleep(0.03)
            with connection:
                connection.settimeout(15)
                qmp = gui.Qmp(connection)
                try:
                    deadline = started + 90
                    while time.monotonic() < deadline and process.poll() is None:
                        text = serial.read_text(errors='replace')
                        if '[FB] READY' in text and boot_seen is None:
                            boot_seen = time.monotonic()
                        if '[RUNTIME] READY DESKTOP' in text:
                            ready_seen = time.monotonic()
                            break
                        if boot_seen is None:
                            time.sleep(0.005)
                            continue
                        qmp.execute('screendump', {'filename': str(ppm)})
                        with Image.open(ppm) as source:
                            image = source.convert('RGB')
                        metrics = inspect_frame(image)
                        if metrics is not None:
                            metrics['observed_ms'] = round((time.monotonic() - boot_seen) * 1000)
                            if not frames or any(metrics[k] != frames[-1][k] for k in ('background', 'jade_digest')):
                                metrics['file'] = f'frame-{len(frames):04d}.png'
                                image.save(evidence / metrics['file'])
                                frames.append(metrics)
                    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
                    if ready_seen is None:
                        ready_seen = time.monotonic()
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
    jade_frames = [f for f in frames if f['jade_pixels'] > 100]
    moving = len(jade_frames) >= 2 and max(f['jade_center_y'] for f in jade_frames) - min(f['jade_center_y'] for f in jade_frames) > 3
    # Black-to-static transitions alone are not evidence of a graded fade.
    intermediate_backgrounds = {tuple(f['background']) for f in frames
                                if tuple(f['background']) not in ((0, 0, 0), (23, 30, 27))}
    fading = len(intermediate_backgrounds) >= 2
    result = {'cpu': cpu, 'iso': str(iso), 'desktop_ready': ready_seen is not None,
              'observed_boot_to_ready_ms': round((ready_seen - boot_seen) * 1000) if boot_seen is not None and ready_seen is not None else None,
              'background_motion_observed': fading, 'jade_rise_observed': moving,
              'frames': frames}
    (evidence / 'observations.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps({k: v for k, v in result.items() if k != 'frames'}, indent=2))
    print('Distinct candidate boot frames:', len(frames))
    print('Evidence:', evidence)
    assert result['desktop_ready'], 'Desktop did not become ready'
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--work', required=True, type=Path)
    parser.add_argument('--iso', type=Path)
    parser.add_argument('--cpu', default='max')
    args = parser.parse_args()
    work = args.work.resolve()
    iso = args.iso.resolve() if args.iso else work / 'desktop.iso'
    assert iso.is_file(), iso
    evidence = Path(tempfile.mkdtemp(prefix='boot-motion-', dir=work))
    run_case(args.qemu, iso, evidence, args.cpu)


if __name__ == '__main__':
    main()
