"""Real Chromium UI against isolated YuanxiangOS Ring3 HTTPS, no installed drivers."""
import argparse
import subprocess
from pathlib import Path
from test_web_management_qemu import ROOT, WORK, LISTEN, PASS, FAIL, free_port, wait_marker


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--browser', required=True)
    args = parser.parse_args()
    directory = WORK / 'qemu-tests/browser-headless-bios'
    directory.mkdir(parents=True, exist_ok=True)
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
    port = free_port()
    command = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(WORK / 'headless.iso'), '-boot', 'd', '-display', 'none',
               '-vga', 'none', '-monitor', 'none', '-serial', 'file:' + str(serial),
               '-no-reboot', '-no-shutdown', '-netdev',
               f'user,id=net0,hostfwd=tcp:127.0.0.1:{port}-:8443', '-device', 'e1000,netdev=net0']
    with (directory / 'stderr.log').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            wait_marker(process, serial, LISTEN, 75)
            subprocess.run(['node', str(ROOT / 'tests/x86_64/web_management_browser_test.mjs'),
                            args.browser, str(port), str(directory)], cwd=ROOT, check=True, timeout=180)
            text = wait_marker(process, serial, PASS, 150)
            assert FAIL not in text
            assert '[WEB-MANAGEMENT] FIXTURE LIFECYCLE PASS' in text
            assert text.count('[WEB-KDF] BEGIN') == 1
            assert text.count('[WEB-KDF] END') == 1
            # Chromium may omit reciprocal TLS close_notify. Preserve
            # the distinction between response delivery and TLS shutdown.
            assert text.count('[WEB-DRIVER] RESPONSE SENT') >= 6
            assert (text.count('[WEB-DRIVER] AUTHENTICATED CLOSE COMPLETE') +
                    text.count('[WEB-DRIVER] AUTHENTICATED CLOSE FAILED') ==
                    text.count('[WEB-DRIVER] RESPONSE SENT'))
            assert text.count('[WEB-DRIVER] LOGIN CONFIRMATION PENDING') <= 1
            assert '[WEB-OWNERSHIP] RING3 CONFIG TIME INSPECT CONTROL LISTEN DENIED PASS' in text
            assert '[WEB-OWNERSHIP] LEGITIMATE CONFIG PRESERVED AND PROBE REAPED PASS' in text
            assert text.count('[WEB-OWNERSHIP] LIVE FOREIGN SOCKET PEER DENIED PASS') == 1
            print('[PASS] Browser connection lifecycle and supervisor cleanup', flush=True)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=10)
            text = serial.read_text(encoding='utf8', errors='replace')
            print(text[-5000:])


if __name__ == '__main__':
    main()
