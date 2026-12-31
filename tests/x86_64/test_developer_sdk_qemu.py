"""Exercise independently compiled Windows SDK applications on the production runtime."""
import time
import test_files_launch_qemu as runner
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    width, height = gui.capture(qmp, 'developer-sdk-desktop').size
    assert width >= 1024 and height >= 600
    x = (width - (12 + 5 * 76)) // 2 + 6 + 3 * 76 + 38
    y = height - 48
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
    gui.wait_marker(serial, '[TERMINAL] CPL3 START PASS', process)
    gui.wait_marker(serial, '[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED', process)
    time.sleep(0.5)

    def command(text, markers):
        baseline = len(serial.read_text(errors='replace'))
        qmp.command(text)
        for marker in markers:
            gui.wait_marker(serial, marker, process, baseline=baseline, timeout=30)
        time.sleep(0.5)
        return serial.read_text(errors='replace')[baseline:]

    command('hello-cli', ('[FOREGROUND] COMPLETED', '[FOREGROUND] EXIT STATUS 0'))
    gui.capture(qmp, 'developer-sdk-cli')
    print('[PASS] Windows SDK CLI executed through real desktop Terminal', flush=True)
    command('hello-dual-mode', ('[FOREGROUND] COMPLETED', '[FOREGROUND] EXIT STATUS 0'))
    gui.capture(qmp, 'developer-sdk-dual-cli')
    print('[PASS] Windows SDK DualMode CLI execution', flush=True)
    evidence = command('/Applications/Hello-service.gapp', ('[FOREGROUND] LAUNCH REJECTED',))
    assert '[DEVELOPER-SDK] SERVICE RING3 PASS' not in evidence
    print('[PASS] Unapproved third-party Service launch denied', flush=True)
    command('hello-gui', ('[FOREGROUND] GUI STARTED', '[DEVELOPER-SDK] GUI RING3 PASS', '[SDK] FIRST FRAME PASS'))
    gui.capture(qmp, 'developer-sdk-gui')
    print('[PASS] Windows SDK GUI executed in Ring3 and rendered first frame', flush=True)
    # Close the standalone GUI and launch DualMode explicitly through Files.
    # The CLI command intentionally selects CLI mode for DualMode applications.
    # The Files-specific acceptance is implemented separately to avoid conflating modes.
    assert process.poll() is None
    evidence = serial.read_text(errors='replace')
    assert 'MEMORY RECLAIM FAILED' not in evidence
    print('[PASS] Developer SDK Desktop acceptance', flush=True)


if __name__ == '__main__':
    runner.exercise = exercise
    runner.main()
