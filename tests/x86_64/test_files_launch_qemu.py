"""Exercise Files application dispatch using real desktop pointer input."""
import argparse
import socket
import shutil
import subprocess
import time
from pathlib import Path
from PIL import ImageChops
import test_apic_input_qemu as gui

ROOT = gui.ROOT
WORK = ROOT / 'build/files-launch-regression'
CHECK_ICONS = False


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    gui.wait_marker(serial, '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP', process)
    time.sleep(2)
    width, height = gui.capture(qmp, 'desktop').size
    assert width >= 1024 and height >= 600, (width, height)
    def move(x, y):
        for _ in range(max(width, height)//60 + 8):
            qmp.move(-60, -60)
            time.sleep(0.035)
        while x or y:
            dx, dy = min(x, 60), min(y, 60)
            qmp.move(dx, dy)
            x -= dx
            y -= dy
            time.sleep(0.035)
        time.sleep(0.2)
    def click(x, y):
        move(x, y)
        qmp.button(True)
        time.sleep(0.15)
        qmp.button(False)
        time.sleep(0.5)
    def snapshot():
        return len(serial.read_text(errors='replace'))
    def wait(marker, baseline):
        gui.wait_marker(serial, marker, process, baseline=baseline)
    dock_x = (width - (12 + 5*76))//2 + 6 + 38
    dock_y = height - 48
    click(dock_x, dock_y)
    files_width = min(960, width-16)
    files_height = min(600, height-92-28-12)
    fx = (width-files_width)//2
    fy = 28+(height-92-28-files_height)//2
    list_x = fx+12+160+12
    row_y = fy+44+50+24+12
    def row(index):
        click(list_x+45, row_y+24*index)
    def close_app(w, h):
        x = (width-w)//2
        y = 28+(height-92-28-h)//2
        click(x+17, y+22)
    root_image = gui.capture(qmp, 'files-root')
    row(0)
    preview = gui.capture(qmp, 'readme-preview')
    assert ImageChops.difference(root_image, preview).getbbox(), 'README preview did not change'
    click(fx+44, fy+64)
    row(3)
    applications_image = gui.capture(qmp, 'applications-list')
    if CHECK_ICONS:
        # Normalize away alternating row backgrounds and selection colors.
        def signature(image, index):
            y = row_y + 24*index - 8
            crop = image.crop((list_x+5, y, list_x+21, y+16)).convert('RGB')
            bg = image.convert('RGB').getpixel((list_x+23, y+8))
            # Rounded corners blend with the current row background. Compare
            # the foreground silhouette rather than background-dependent RGB.
            return tuple(max(abs(a-b) for a, b in zip(pixel, bg)) >= 32
                         for pixel in crop.getdata())
        icons = [signature(applications_image, i) for i in range(8)]
        assert all(sum(icon) >= 24 for icon in icons), 'Missing or incomplete icon'
        assert icons[0] == icons[1], 'Diagnostic icons differ'
        assert icons[2] == icons[3] == icons[4] == icons[5], 'Application icons differ'
        assert len({icons[i] for i in (0, 2, 6, 7)}) == 4, 'File categories must have four distinct icons'
        root_icons = [signature(root_image, i) for i in range(4)]
        assert root_icons[0] == root_icons[1], 'Text document icons differ'
        assert root_icons[2] == root_icons[3], 'Folder icons differ'
        assert len({root_icons[0], root_icons[2], *[icons[i] for i in (0, 2, 6, 7)]}) == 6, 'Expected six distinct file icons'
        print('PASS: six native file icon categories rendered in real Files window', flush=True)
    # Boot module order is fixed by the independent image builder.
    baseline = snapshot()
    row(2)
    wait('[USERAPP] COUNTER PROCESS STARTED', baseline)
    # CounterUser predates the generic GUI SDK frame marker.
    wait('[COUNTER-USER] CPL3 IPC PASS', baseline)
    time.sleep(1)
    counter_image = gui.capture(qmp, 'counter-opened')
    assert ImageChops.difference(applications_image.crop((width//2-100, height//2-80, width//2+100, height//2+80)), counter_image.crop((width//2-100, height//2-80, width//2+100, height//2+80))).getbbox(), 'Counter window did not render'
    close_app(400, 320)
    wait('[USERAPP] COUNTER MEMORY RECLAIM PASS', baseline)
    wait('[USERAPP] COUNTER PROCESS RECLAIMED', baseline)
    baseline = snapshot()
    row(3)
    wait('[USERAPP] COLORS PROCESS STARTED', baseline)
    wait('[SDK] FIRST FRAME PASS', baseline)
    gui.capture(qmp, 'colors-opened')
    close_app(360, 260)
    wait('[USERAPP] COLORS MEMORY RECLAIM PASS', baseline)
    wait('[USERAPP] COLORS PROCESS RECLAIMED', baseline)
    baseline = snapshot()
    row(4)
    wait('[USERAPP] TERMINAL PROCESS STARTED', baseline)
    wait('[TERMINAL] CPL3 START PASS', baseline)
    wait('[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED', baseline)
    gui.capture(qmp, 'terminal-opened')
    qmp.command('exit')
    wait('[USERAPP] TERMINAL MEMORY RECLAIM PASS', baseline)
    wait('[USERAPP] TERMINAL PROCESS RECLAIMED', baseline)
    # The current eight-application migration fixture includes LogViewer at row 5.
    baseline = snapshot()
    row(5)
    wait('[USERAPP] LOG VIEWER PROCESS STARTED', baseline)
    wait('[CAPABILITY] TRUSTED LOG VIEWER READ ONLY GRANTED', baseline)
    wait('[LOG-VIEWER] INITIAL QUERY PASS', baseline)
    wait('[LOG-VIEWER] SERVICE CONTROL DENIED PASS', baseline)
    wait('[SDK] FIRST FRAME PASS', baseline)
    gui.capture(qmp, 'log-viewer-opened')
    close_app(900, 480)
    wait('[USERAPP] LOG VIEWER MEMORY RECLAIM PASS', baseline)
    wait('[USERAPP] LOG VIEWER PROCESS RECLAIMED', baseline)
    for index in (0, 1, 6, 7):
        baseline = snapshot()
        row(index)
        time.sleep(0.5)
        text = serial.read_text(errors='replace')[baseline:]
        assert 'PROCESS STARTED' not in text, (index, text)
    gui.capture(qmp, 'non-desktop-rejected')
    # Keyboard navigation and Enter must use the same launch policy.
    baseline = snapshot()
    # The last rejected mouse selection is row 7. Navigate to row 0
    # (legacy Counter.gapp), not row 2 (launchable CounterUser.gapp).
    for _ in range(7):
        qmp.key('up')
        time.sleep(0.15)
    qmp.key('ret')
    time.sleep(0.5)
    assert 'PROCESS STARTED' not in serial.read_text(errors='replace')[baseline:]
    qmp.key('down')
    time.sleep(0.15)
    qmp.key('down')
    time.sleep(0.15)
    qmp.key('ret')
    wait('[USERAPP] COUNTER PROCESS STARTED', baseline)
    wait('[COUNTER-USER] CPL3 IPC PASS', baseline)
    # Focus Files via its dock entry and reopen the same executable.
    # Existing instance must be activated rather than duplicated.
    click(dock_x, dock_y)
    row(2)
    time.sleep(0.5)
    assert serial.read_text(errors='replace')[baseline:].count('[USERAPP] COUNTER PROCESS STARTED') == 1
    close_app(400, 320)
    wait('[USERAPP] COUNTER MEMORY RECLAIM PASS', baseline)
    wait('[USERAPP] COUNTER PROCESS RECLAIMED', baseline)
    if WORK.name in ('jobs', 'sdk'):
        baseline = snapshot()
        click(dock_x, dock_y)
        row(11)
        wait('[USERAPP] DUAL MODE PROBE PROCESS STARTED', baseline)
        wait('[DUALMODE] GUI STARTUP PASS', baseline)
        wait('[SDK] FIRST FRAME PASS', baseline)
        gui.capture(qmp, 'dual-mode-gui-opened')
        click(dock_x, dock_y)
        row(11)
        time.sleep(0.5)
        assert serial.read_text(errors='replace')[baseline:].count('[USERAPP] DUAL MODE PROBE PROCESS STARTED') == 1
        close_app(360, 260)
        wait('[USERAPP] DUAL MODE PROBE MEMORY RECLAIM PASS', baseline)
        wait('[USERAPP] DUAL MODE PROBE PROCESS RECLAIMED', baseline)
        print('PASS: DualMode GUI StartupContext, Files launch, single-instance activation and reclamation', flush=True)
    assert process.poll() is None
    assert 'MEMORY RECLAIM FAILED' not in serial.read_text(errors='replace')
    print('PASS: real Files clicks, four desktop applications, resource reclamation and non-desktop rejection', flush=True)


def main():
    global WORK, CHECK_ICONS
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--work', type=Path, default=WORK)
    parser.add_argument('--check-icons', action='store_true')
    args = parser.parse_args()
    CHECK_ICONS = args.check_icons
    WORK = args.work.resolve()
    import tempfile
    directory = Path(tempfile.mkdtemp(prefix='files-input-', dir=WORK))
    gui.WORK = directory
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    command = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(WORK/'desktop.iso'), '-boot', 'd', '-display', 'none',
               '-monitor', 'none', '-serial', 'file:'+str(serial), '-nic', 'none',
               '-no-reboot', '-qmp', 'tcp:127.0.0.1:'+str(port)+',server=on,wait=off']
    if args.firmware:
        variables = directory/'vars.fd'
        shutil.copyfile(args.firmware.parent/'edk2-i386-vars.fd', variables)
        command.extend(('-drive', 'if=pflash,format=raw,unit=0,readonly=on,file='+str(args.firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file='+str(variables)))
    print('Evidence:', directory, flush=True)
    with (directory/'stderr.log').open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic()+15
            while True:
                try:
                    connection = socket.create_connection(('127.0.0.1', port), timeout=2)
                    break
                except OSError:
                    if process.poll() is not None or time.monotonic()>=deadline:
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
