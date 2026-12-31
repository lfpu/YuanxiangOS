"""Exercise foreground CLI execution through real desktop keyboard input."""
import time
import test_files_launch_qemu as runner
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    width, height = gui.capture(qmp, 'foreground-desktop').size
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
    gui.wait_marker(serial, '[SDK] FIRST FRAME PASS', process)
    time.sleep(0.5)

    def snapshot():
        return len(serial.read_text(errors='replace'))

    def wait(marker, baseline):
        gui.wait_marker(serial, marker, process, baseline=baseline)
        time.sleep(0.5)

    def ctrl(key):
        qmp.execute('send-key', {'keys': [{'type': 'qcode', 'data': 'ctrl'}, {'type': 'qcode', 'data': key}], 'hold-time': 100})
        time.sleep(0.3)

    baseline = snapshot()
    qmp.command('stdio-probe T')
    wait('[FOREGROUND] COMPLETED', baseline)
    wait('[FOREGROUND] EXIT STATUS 75', baseline)
    gui.capture(qmp, 'foreground-timeout-completed')

    baseline = snapshot()
    qmp.command('stdio-probe F')
    wait('[FOREGROUND] FAULTED', baseline)
    gui.capture(qmp, 'foreground-fault')

    baseline = snapshot()
    qmp.command('stdio-probe K')
    time.sleep(1)
    ctrl('c')
    wait('[FOREGROUND] CANCELLED', baseline)
    wait('[FOREGROUND] EXIT STATUS 130', baseline)
    gui.capture(qmp, 'foreground-cancelled')

    baseline = snapshot()
    qmp.command('stdio-probe I')
    time.sleep(1)
    gui.capture(qmp, 'foreground-input-ready')
    qmp.command('abc')
    ctrl('d')
    wait('[STDIO-INTERACTIVE] EXACT INPUT AND EOF PASS', baseline)
    wait('[FOREGROUND] COMPLETED', baseline)
    wait('[FOREGROUND] EXIT STATUS 76', baseline)
    gui.capture(qmp, 'foreground-input-eof')

    baseline = snapshot()
    qmp.command('missing-app')
    wait('[FOREGROUND] LAUNCH REJECTED', baseline)
    wait('[FOREGROUND] EXIT STATUS -2', baseline)

    baseline = snapshot()
    qmp.command('cd /Applications')
    qmp.command('./StdioProbe.gapp T')
    wait('[FOREGROUND] COMPLETED', baseline)
    wait('[FOREGROUND] EXIT STATUS 75', baseline)
    gui.capture(qmp, 'foreground-relative-path')

    # Exercise dynamic TAB completion rather than submitting the full name.
    baseline = snapshot()
    for key in ('s', 't', 'd', 'i', 'o'):
        qmp.key(key)
    qmp.key('tab')
    qmp.key('spc')
    qmp.execute('send-key', {'keys': [{'type': 'qcode', 'data': 'shift'}, {'type': 'qcode', 'data': 't'}], 'hold-time': 60})
    qmp.key('ret')
    wait('[FOREGROUND] EXIT STATUS 75', baseline)
    gui.capture(qmp, 'foreground-dynamic-completion')

    # The terminal alias must activate the existing GUI instance.
    baseline = snapshot()
    qmp.command('term')
    wait('[FOREGROUND] GUI STARTED', baseline)
    assert '[USERAPP] TERMINAL PROCESS STARTED' not in serial.read_text(errors='replace')[baseline:]

    # Optional milestone 9 acceptance, isolated from the milestone 7 baseline.
    if runner.WORK.name in ('jobs', 'sdk'):
        baseline = snapshot()
        qmp.command('dual-probe')
        wait('[FOREGROUND] COMPLETED', baseline)
        wait('[FOREGROUND] EXIT STATUS 0', baseline)
        gui.capture(qmp, 'dual-mode-local-cli')
        assert '[USERAPP] DUAL MODE PROBE PROCESS STARTED' not in serial.read_text(errors='replace')[baseline:]
        print('PASS: DualMode local Terminal CLI execution without GUI launch', flush=True)
        import re
        def background_command(text):
            for char in text:
                key = {' ': 'spc', '-': 'minus'}.get(char, char)
                if 'A' <= char <= 'Z':
                    qmp.execute('send-key', {'keys': [{'type': 'qcode', 'data': 'shift'}, {'type': 'qcode', 'data': char.lower()}], 'hold-time': 60})
                    time.sleep(0.12)
                else:
                    qmp.key(key)
            qmp.key('spc')
            qmp.execute('send-key', {'keys': [{'type': 'qcode', 'data': 'shift'}, {'type': 'qcode', 'data': '7'}], 'hold-time': 60})
            time.sleep(0.12)
            qmp.key('ret')
        baseline = snapshot()
        background_command('stdio-probe L')
        wait('[BACKGROUND] HANDLE ', baseline)
        qmp.command('stdio-probe T')
        wait('[FOREGROUND] EXIT STATUS 75', baseline)
        assert '[BACKGROUND] COMPLETED' not in serial.read_text(errors='replace')[baseline:]
        wait('[BACKGROUND] EXIT STATUS 78', baseline)
        print('PASS: background job runs while foreground CLI completes independently', flush=True)
        baseline = snapshot()
        background_command('stdio-probe R')
        wait('[BACKGROUND] EXIT STATUS 82', baseline)
        print('PASS: background stdin receives immediate EOF', flush=True)
        baseline = snapshot()
        background_command('stdio-probe L')
        wait('[BACKGROUND] HANDLE ', baseline)
        evidence = serial.read_text(errors='replace')[baseline:]
        handle = re.search(r'\[BACKGROUND\] HANDLE (\d+)', evidence).group(1)
        qmp.command('jobs')
        qmp.command('cancel-job ' + handle)
        wait('[BACKGROUND] CANCEL REQUESTED', baseline)
        wait('[BACKGROUND] CANCELLED', baseline)
        wait('[BACKGROUND] EXIT STATUS 130', baseline)
        gui.capture(qmp, 'background-cancelled')
        print('PASS: owner-scoped background cancellation and exit status 130', flush=True)
        baseline = snapshot()
        qmp.command('stdio-probe T')
        wait('[FOREGROUND] EXIT STATUS 75', baseline)
        print('PASS: foreground remains usable after background cancellation', flush=True)
    baseline = snapshot()
    qmp.command('logs')
    wait('[TERMINAL] LOG QUERY PASS', baseline)
    baseline = snapshot()
    qmp.command('exit')
    wait('[USERAPP] TERMINAL PROCESS RECLAIMED', baseline)
    assert process.poll() is None
    assert 'MEMORY RECLAIM FAILED' not in serial.read_text(errors='replace')
    print('PASS: foreground lifecycle, real keyboard cancellation and EOF, relative launch and management regression', flush=True)


if __name__ == '__main__':
    runner.exercise = exercise
    runner.main()
