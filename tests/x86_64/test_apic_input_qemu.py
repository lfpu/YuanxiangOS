"""Exercise real PS/2 input through APIC using a disposable QEMU instance."""
import argparse
import json
import socket
import shutil
import subprocess
import tempfile
import time
from pathlib import Path
from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance'


class Qmp:
    def __init__(self, connection):
        self.connection = connection
        self.stream = connection.makefile('rb')
        greeting = self.receive()
        assert 'QMP' in greeting, greeting
        self.sequence = 0
        self.execute('qmp_capabilities')

    def receive(self):
        line = self.stream.readline()
        if not line:
            raise RuntimeError('QMP connection closed')
        return json.loads(line)

    def execute(self, command, arguments=None):
        self.sequence += 1
        request = {'execute': command, 'id': self.sequence}
        if arguments is not None:
            request['arguments'] = arguments
        self.connection.sendall((json.dumps(request) + '\r\n').encode())
        for _ in range(1000):
            reply = self.receive()
            if reply.get('id') != self.sequence:
                continue
            if 'error' in reply:
                raise RuntimeError(str(reply['error']))
            return reply.get('return')
        raise RuntimeError('QMP response limit exceeded')

    def move(self, dx, dy):
        self.execute('input-send-event', {'events': [
            {'type': 'rel', 'data': {'axis': 'x', 'value': dx}},
            {'type': 'rel', 'data': {'axis': 'y', 'value': dy}}]})

    def button(self, down):
        self.execute('input-send-event', {'events': [
            {'type': 'btn', 'data': {'down': down, 'button': 'left'}}]})

    def key(self, name):
        self.execute('send-key', {'keys': [{'type': 'qcode', 'data': name}], 'hold-time': 60})
        time.sleep(0.12)

    def command(self, text):
        for char in text:
            key = {' ': 'spc', '-': 'minus', '/': 'slash', '.': 'dot'}.get(char, char)
            if 'A' <= char <= 'Z':
                self.execute('send-key', {'keys': [{'type': 'qcode', 'data': 'shift'},
                                                  {'type': 'qcode', 'data': char.lower()}],
                                          'hold-time': 60})
                time.sleep(0.12)
            else:
                self.key(key)
        self.key('ret')
        time.sleep(0.5)

    def close(self):
        self.stream.close()


def wait_marker(serial, marker, process, timeout=30, baseline=0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        text = serial.read_text(errors='replace')
        for failure in ('[CPU] EXCEPTION FAILED', '[IRQ] APIC PIT DELIVERY FAILED',
                        '[IRQ] APIC ROUTE UPDATE FAILED', '[RUNTIME-PROBE] FAIL'):
            assert failure not in text, failure
        if marker in text[baseline:]:
            return
        if process.poll() is not None:
            raise RuntimeError('QEMU exited early')
        time.sleep(0.1)
    raise RuntimeError('Missing guest marker: ' + marker + '; log=' + str(serial))


def capture(qmp, label):
    ppm = WORK / ('apic-input-' + label + '.ppm')
    qmp.execute('screendump', {'filename': str(ppm)})
    with Image.open(ppm) as source:
        image = source.convert('RGB')
    image.save(WORK / ('apic-input-' + label + '.png'))
    ppm.unlink()
    return image


def exercise_input(qmp, serial, process, expect_denied=False):
    wait_marker(serial, '[IRQ] APIC BACKEND ACTIVE', process)
    wait_marker(serial, '[IRQ] APIC PIT DELIVERY PASS', process)
    wait_marker(serial, '[RUNTIME] READY DESKTOP', process)
    wait_marker(serial, '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP', process)
    time.sleep(2)
    desktop = capture(qmp, 'desktop-before')
    width, height = desktop.size
    assert width >= 800 and height >= 600, desktop.size
    baseline = len(serial.read_text(errors='replace'))
    # Move the guest PS/2 pointer to the upper-left boundary.
    for _ in range(max(width, height) // 60 + 8):
        qmp.move(-60, -60)
        time.sleep(0.04)
    wait_marker(serial, '[IRQ] APIC MOUSE PACKET DELIVERY PASS', process)
    # Pacific non-compact dock: five icons, Terminal is index 3.
    dx = (width - (12 + 5 * 76)) // 2 + 6 + 3 * 76 + 38
    dy = height - 48
    while dx or dy:
        sx = max(-60, min(60, dx))
        sy = max(-60, min(60, dy))
        qmp.move(sx, sy)
        dx -= sx
        dy -= sy
        time.sleep(0.04)
    time.sleep(0.3)
    capture(qmp, 'before-click')
    qmp.button(True)
    time.sleep(0.15)
    qmp.button(False)
    if not expect_denied:
        wait_marker(serial, '[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED', process, baseline=baseline)
    wait_marker(serial, '[TERMINAL] CPL3 START PASS', process, baseline=baseline)
    wait_marker(serial, '[SDK] FIRST FRAME PASS', process, baseline=baseline)
    time.sleep(0.5)
    opened = capture(qmp, 'terminal-opened')
    for command in ('help', 'version', 'netstat', 'free', 'ps', 'pwd', 'ls', 'sshd status'):
        qmp.command(command)
    if expect_denied:
        wait_marker(serial, '[TERMINAL] SSH MANAGEMENT PERMISSION DENIED', process, baseline=baseline)
        text = serial.read_text(errors='replace')[baseline:]
        assert '[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED' not in text
        assert '[TERMINAL] SSH MANAGEMENT STATUS AUTHORIZED' not in text
        print('[PASS] Modified Terminal with unchanged App ID denied SSH management', flush=True)
    else:
        wait_marker(serial, '[TERMINAL] SSH MANAGEMENT STATUS AUTHORIZED', process, baseline=baseline)
        assert '[TERMINAL] SSH MANAGEMENT PERMISSION DENIED' not in serial.read_text(errors='replace')[baseline:]
    wait_marker(serial, '[IRQ] APIC KEYBOARD DELIVERY PASS', process)
    result = capture(qmp, 'terminal-commands')
    assert ImageChops.difference(opened, result).getbbox(), 'Terminal output did not change'
    qmp.command('exit')
    wait_marker(serial, '[USERAPP] TERMINAL MEMORY RECLAIM PASS', process, baseline=baseline)
    wait_marker(serial, '[USERAPP] TERMINAL PROCESS RECLAIMED', process, baseline=baseline)
    capture(qmp, 'terminal-closed')
    assert process.poll() is None
    print('[PASS] APIC mouse and keyboard IRQ delivery, Terminal launch, rendering, exit and resource reclamation', flush=True)


def run_case(qemu, firmware, lapic=False, expect_denied=False):
    WORK.mkdir(parents=True, exist_ok=True)
    image = WORK / 'capability-negative' / 'desktop.iso' if expect_denied else WORK / 'desktop.iso'
    label = 'apic-input-uefi-lapic-icount' if lapic else 'apic-input-uefi'
    if expect_denied:
        label += '-capability-negative'
    serial = WORK / (label + '.log')
    assert image.is_file(), image
    assert firmware.is_file(), firmware
    serial.write_bytes(b'')
    with tempfile.TemporaryDirectory(prefix='apic-input-', dir=WORK) as directory:
        variables = Path(directory) / 'vars.fd'
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        with socket.socket() as listener:
            listener.bind(('127.0.0.1', 0))
            port = listener.getsockname()[1]
        command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-nic', 'none',
                   '-qmp', 'tcp:127.0.0.1:' + str(port) + ',server=on,wait=off',
                   '-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                   '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)]
        if lapic:
            command += ['-accel', 'tcg,thread=single', '-icount', 'shift=3,align=on,sleep=on']
        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 15
                connection = None
                while time.monotonic() < deadline:
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited before QMP connection')
                    try:
                        connection = socket.create_connection(('127.0.0.1', port), timeout=2)
                        break
                    except OSError:
                        time.sleep(0.2)
                if connection is None:
                    raise RuntimeError('QMP connection timeout')
                with connection:
                    connection.settimeout(15)
                    qmp = Qmp(connection)
                    try:
                        if lapic:
                            wait_marker(serial, '[CLOCK-EVENT] LAPIC 100 HZ ACTIVE', process, timeout=60)
                            wait_marker(serial, '[CLOCK-EVENT] LAPIC EXCLUSIVE SCHEDULER SOURCE PASS', process)
                        if WORK.name == 'irq-affinity':
                            wait_marker(serial, '[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED', process, timeout=60)
                        exercise_input(qmp, serial, process, expect_denied)
                        if WORK.name == 'irq-affinity':
                            text = serial.read_text(errors='replace')
                            assert text.count('[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED') == 1
                            assert '[IRQ-AFFINITY] BSP ROUTE READBACK FAILED' not in text
                            assert '[IRQ-AFFINITY] UNAUTHORIZED TARGET ACCEPTED' not in text
                            assert process.poll() is None
                            print('IRQ affinity and real PS/2 input acceptance PASS', flush=True)
                        if lapic:
                            text = serial.read_text(errors='replace')
                            for marker in ('[CLOCK-EVENT] LAPIC WATCHDOG STALL',
                                           '[CLOCK-EVENT] LAPIC ACTIVATION REJECTED',
                                           '[APIC-TIMER] PIT CLOCK EVENT RETAINED',
                                           '[CLOCK-SOURCE] HPET RUNTIME FAILURE',
                                           '[CPU] EXCEPTION FAILED'):
                                assert marker not in text, marker
                            print('[PASS] LAPIC scheduling retained throughout PS/2 and Terminal interaction', flush=True)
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


def main():
    global WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path, required=True)
    parser.add_argument('--irq-affinity-regression', action='store_true',
                        help='Use the latest isolated BSP IRQ affinity acceptance image')
    parser.add_argument('--lapic', action='store_true', help='Require LAPIC scheduling during interactive input acceptance')
    parser.add_argument('--capability-negative', action='store_true', help='Use the isolated modified-Terminal authorization rejection image')
    args = parser.parse_args()
    if args.capability_negative and args.lapic:
        parser.error('Capability negative fixture uses the APIC PIT input configuration')
    if args.irq_affinity_regression:
        if args.lapic or args.capability_negative:
            parser.error('IRQ affinity input acceptance excludes other fixtures')
        WORK = WORK / 'irq-affinity'
    run_case(args.qemu, args.firmware.resolve(), args.lapic, args.capability_negative)


if __name__ == '__main__':
    main()
