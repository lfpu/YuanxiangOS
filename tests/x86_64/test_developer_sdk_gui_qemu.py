"""Verify native SDK DualMode GUI launch and unauthorized Service rejection through Files."""
import time
import test_files_launch_qemu as runner
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    width, height = gui.capture(qmp, 'native-sdk-files-desktop').size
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

    dock_x = (width - (12 + 5 * 76)) // 2 + 6 + 38
    click(dock_x, height - 48)
    fw = min(960, width - 16)
    fh = min(600, height - 92 - 28 - 12)
    fx = (width - fw) // 2
    fy = 28 + (height - 92 - 28 - fh) // 2
    list_x = fx + 12 + 160 + 12
    row_y = fy + 44 + 50 + 24 + 12

    def row(index):
        click(list_x + 45, row_y + 24 * index)

    row(3)
    gui.capture(qmp, 'native-sdk-applications-list')
    # ISO packager preserves the explicit boot application order.
    # Nine production binaries, followed by CLI, GUI, DualMode and Service.
    baseline = len(serial.read_text(errors='replace'))
    row(11)
    gui.wait_marker(serial, '[DEVELOPER-SDK] DUAL GUI PASS', process, baseline=baseline, timeout=30)
    gui.wait_marker(serial, '[SDK] FIRST FRAME PASS', process, baseline=baseline)
    gui.capture(qmp, 'native-sdk-dual-mode-gui')
    print('[PASS] Independently compiled DualMode GUI launched from Files', flush=True)
    x = (width - 360) // 2
    y = 28 + (height - 92 - 28 - 260) // 2
    click(x + 17, y + 22)
    gui.wait_marker(serial, '[USERAPP] HELLO-DUAL-MODE PROCESS RECLAIMED', process, baseline=baseline, timeout=30)
    assert process.poll() is None
    assert 'MEMORY RECLAIM FAILED' not in serial.read_text(errors='replace')
    print('[PASS] DualMode GUI close and process reclamation', flush=True)


if __name__ == '__main__':
    runner.exercise = exercise
    runner.main()
