"""Verify local Terminal log queries through real QEMU desktop input."""
import time
from PIL import ImageChops
import test_files_launch_qemu as runner
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    width, height = gui.capture(qmp, 'log-desktop').size
    assert width >= 1024 and height >= 600

    def click(x, y):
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
        qmp.button(True)
        time.sleep(0.15)
        qmp.button(False)
        time.sleep(0.5)

    baseline = len(serial.read_text(errors='replace'))
    click((width - (12 + 5 * 76)) // 2 + 6 + 3 * 76 + 38, height - 48)
    gui.wait_marker(serial, '[TERMINAL] CPL3 START PASS', process, baseline=baseline)
    gui.wait_marker(serial, '[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED', process, baseline=baseline)
    gui.wait_marker(serial, '[SDK] FIRST FRAME PASS', process, baseline=baseline)
    for command in ('logs', 'logs http', 'logs error', 'logs runtime info'):
        baseline = len(serial.read_text(errors='replace'))
        qmp.command(command)
        gui.wait_marker(serial, '[TERMINAL] LOG QUERY PASS', process, baseline=baseline)
    gui.capture(qmp, 'terminal-logs')
    baseline = len(serial.read_text(errors='replace'))
    qmp.command('logs invalid-filter')
    gui.wait_marker(serial, '[TERMINAL] LOG QUERY REJECTED', process, baseline=baseline)
    qmp.command('exit')
    gui.wait_marker(serial, '[USERAPP] TERMINAL PROCESS RECLAIMED', process)
    assert process.poll() is None
    print('PASS: real Terminal log queries, source and level filters, invalid filter rejection', flush=True)

    # Open Files and launch the newly registered executable.
    gui.wait_marker(serial, '[USERAPP] REGISTERED /Applications/LogViewer.gapp', process)
    click((width - (12 + 5 * 76)) // 2 + 6 + 38, height - 48)
    fw, fh = min(960, width - 16), min(600, height - 92 - 28 - 12)
    fx, fy = (width - fw) // 2, 28 + (height - 92 - 28 - fh) // 2
    # The Files window starts at root. Applications is the fourth row,
    # not the Back button in the toolbar.
    click(fx + 12 + 160 + 12 + 45, fy + 44 + 50 + 24 + 12 + 24 * 3)
    time.sleep(0.5)
    gui.capture(qmp, 'log-applications-list')
    baseline = len(serial.read_text(errors='replace'))
    click(fx + 12 + 160 + 12 + 45, fy + 44 + 50 + 24 + 12 + 24 * 8)
    gui.wait_marker(serial, '[CAPABILITY] TRUSTED LOG VIEWER READ ONLY GRANTED', process, baseline=baseline)
    gui.wait_marker(serial, '[LOG-VIEWER] INITIAL QUERY PASS', process, baseline=baseline)
    gui.wait_marker(serial, '[LOG-VIEWER] SERVICE CONTROL DENIED PASS', process, baseline=baseline)
    gui.wait_marker(serial, '[SDK] FIRST FRAME PASS', process, baseline=baseline)
    time.sleep(2)
    initial = gui.capture(qmp, 'log-viewer-initial')
    for key in ('z', 'z', 'z', 'z'):
        qmp.key(key)
    time.sleep(0.5)
    filtered = gui.capture(qmp, 'log-viewer-search')
    assert ImageChops.difference(initial, filtered).getbbox(), 'Keyword search did not change the frame'
    qmp.key('esc')
    qmp.key('ret')
    time.sleep(2)
    gui.capture(qmp, 'log-viewer-refreshed')
    assert process.poll() is None
    print('PASS: real Log Viewer launch, read-only authorization, initial query, keyword search and refresh', flush=True)


if __name__ == '__main__':
    runner.exercise = exercise
    runner.main()
