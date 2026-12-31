"""Isolated TLS Ring3 runtime acceptance; no networking or credentials."""
import argparse
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-tls'


def run_case(qemu, mode, entropy):
    name = mode + '-' + entropy
    serial = WORK / (name + '.serial.log')
    stderr = WORK / (name + '.stderr.log')
    image = WORK / (mode + '.iso')
    if not image.is_file():
        raise RuntimeError('Missing isolated image: ' + str(image))
    serial.write_bytes(b'')
    expected = ('[TLS-PROBE] RING3 RNG SUCCESS AND LIFECYCLE PASS'
                if entropy == 'available' else
                '[TLS-PROBE] RING3 RNG UNAVAILABLE FAIL-CLOSED PASS')
    cpu = 'max,+rdrand' if entropy == 'available' else 'max,-rdrand'
    command = [qemu, '-accel', 'tcg', '-machine', 'pc', '-cpu', cpu,
               '-smp', '1', '-m', '512', '-cdrom', str(image), '-boot', 'd',
               '-display', 'none', '-monitor', 'none', '-nic', 'none',
               '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown']
    passed = False
    with stderr.open('wb') as errors:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.DEVNULL,
                                   stderr=errors)
        try:
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                text = serial.read_text(encoding='utf-8', errors='replace')
                if '[TLS-RUNTIME-FIXTURE] FAIL' in text:
                    break
                if expected in text and '[TLS-RUNTIME-FIXTURE] PASS' in text:
                    passed = True
                    break
                if process.poll() is not None:
                    break
                time.sleep(0.2)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
    text = serial.read_text(encoding='utf-8', errors='replace')
    for line in text.splitlines():
        if '[TLS-PROBE]' in line or '[TLS-RUNTIME-FIXTURE]' in line:
            print(line, flush=True)
    if not passed:
        print('Last serial lines:', flush=True)
        print('\n'.join(text.splitlines()[-12:]), flush=True)
        print(stderr.read_text(encoding='utf-8', errors='replace')[-1000:], flush=True)
        raise AssertionError(name + ': TLS runtime acceptance failed')
    print('[PASS] ' + name, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--mode', choices=('desktop', 'headless'), required=True)
    parser.add_argument('--entropy', choices=('available', 'unavailable'), required=True)
    args = parser.parse_args()
    run_case(args.qemu, args.mode, args.entropy)


if __name__ == '__main__':
    main()
