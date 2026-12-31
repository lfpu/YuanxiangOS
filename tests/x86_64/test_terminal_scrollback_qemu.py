"""Exercise Pacific Terminal scrollback and cursor positioning through real QEMU input."""
import argparse
import time
from pathlib import Path
from PIL import ImageChops
import test_files_launch_qemu as runner
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    width, height = gui.capture(qmp, 'desktop').size
    assert width >= 1024 and height >= 600
    def move(x, y):
        for _ in range(max(width, height)//60 + 8):
            qmp.move(-60, -60)
            time.sleep(0.035)
        while x or y:
            dx, dy = min(60, x), min(60, y)
            qmp.move(dx, dy)
            x -= dx
            y -= dy
            time.sleep(0.035)
        time.sleep(0.2)
    def click():
        qmp.button(True)
        time.sleep(0.15)
        qmp.button(False)
        time.sleep(0.5)
    def frame(label):
        time.sleep(0.6)
        return gui.capture(qmp, label)
    def shift_page(key):
        qmp.execute('send-key', {'keys': [{'type': 'qcode', 'data': 'shift'}, {'type': 'qcode', 'data': key}], 'hold-time': 80})
        time.sleep(0.4)
    def wheel(direction):
        for down in (True, False):
            qmp.execute('input-send-event', {'events': [{'type': 'btn', 'data': {'button': direction, 'down': down}}]})
        time.sleep(0.3)
    move((width - (12 + 5*76))//2 + 6 + 3*76 + 38, height-48)
    baseline = len(serial.read_text(errors='replace'))
    click()
    gui.wait_marker(serial, '[TERMINAL] CPL3 START PASS', process, baseline=baseline)
    gui.wait_marker(serial, '[SDK] FIRST FRAME PASS', process, baseline=baseline)
    gui.wait_marker(serial, '[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED', process, baseline=baseline)
    move(0, 0)
    qmp.command('clear')
    empty = frame('empty')
    # Detect the exact underline color and verify horizontal glyph advance.
    def caret(image):
        pixels = image.load()
        matches = []
        for y in range(height):
            for x in range(width-7):
                if pixels[x, y] == (133, 224, 174) and all(pixels[x+i, y] == (133, 224, 174) for i in range(8)):
                    if y+1 < height and all(pixels[x+i, y+1] == (133, 224, 174) for i in range(8)):
                        matches.append((x, y))
        assert len(matches) == 1, matches
        return matches[0]
    x0, y0 = caret(empty)
    for _ in range(24):
        qmp.key('a')
    x1, y1 = caret(frame('cursor-long-input'))
    assert x1-x0 == 24*8 and y1 == y0, (x0, y0, x1, y1)
    qmp.key('left')
    x2, y2 = caret(frame('cursor-left'))
    assert x2 == x1-8 and y2 == y1
    for _ in range(24):
        qmp.key('right')
    for _ in range(24):
        qmp.key('backspace')
    assert caret(frame('cursor-reset')) == (x0, y0)
    print('[PASS] Real graphical cursor advances by exactly eight pixels per character', flush=True)
    for command in ('help', 'server status', 'service list', 'free', 'ps', 'version', 'pwd', 'ls', 'help'):
        qmp.command(command)
    gui.wait_marker(serial, '[TERMINAL] PTY WORKER COMMAND PASS', process, baseline=baseline)
    latest = frame('latest')
    shift_page('pgup')
    older = frame('page-up')
    assert ImageChops.difference(latest, older).getbbox(), 'PageUp did not scroll'
    shift_page('pgdn')
    assert ImageChops.difference(latest, frame('page-down')).getbbox() is None, 'PageDown failed to return'
    print('[PASS] Real Shift+PageUp/PageDown historical navigation', flush=True)
    move(width//2, height//2)
    before = frame('wheel-before')
    wheel('wheel-up')
    after = frame('wheel-up')
    assert ImageChops.difference(before, after).getbbox(), 'Mouse wheel did not scroll'
    wheel('wheel-down')
    assert ImageChops.difference(before, frame('wheel-down')).getbbox() is None, 'Mouse wheel did not return'
    print('[PASS] Real PS/2 mouse wheel navigation and return', flush=True)
    # Locate the rendered scrollbar thumb by its exact foreground color.
    pixels = before.load()
    thumb = [(x, y) for y in range(height) for x in range(width) if pixels[x, y] == (116, 130, 148)]
    assert thumb, 'Scrollbar thumb missing'
    tx = (min(x for x, y in thumb) + max(x for x, y in thumb)) // 2
    ty = (min(y for x, y in thumb) + max(y for x, y in thumb)) // 2
    move(tx, ty)
    drag_before = frame('scrollbar-before')
    qmp.button(True)
    time.sleep(0.15)
    for _ in range(5):
        qmp.move(0, -60)
        time.sleep(0.12)
    qmp.button(False)
    time.sleep(0.3)
    move(tx, ty)
    assert ImageChops.difference(drag_before, frame('scrollbar-dragged')).getbbox(), 'Scrollbar drag did not scroll'
    qmp.key('v')
    qmp.key('backspace')
    assert ImageChops.difference(drag_before, frame('scrollbar-follow')).getbbox() is None, 'Scrollbar follow failed'
    print('[PASS] Real scrollbar thumb dragging and return to latest output', flush=True)
    move(width//2, height//2)
    shift_page('pgup')
    qmp.key('v')
    qmp.key('backspace')
    assert ImageChops.difference(before, frame('typing-follow')).getbbox() is None, 'Typing did not restore latest output'
    qmp.command('exit')
    gui.wait_marker(serial, '[USERAPP] TERMINAL MEMORY RECLAIM PASS', process, baseline=baseline)
    gui.wait_marker(serial, '[USERAPP] TERMINAL PROCESS RECLAIMED', process, baseline=baseline)
    assert process.poll() is None
    print('[PASS] Terminal typing follow, trusted management, PTY commands and resource reclamation', flush=True)


if __name__ == '__main__':
    runner.exercise = exercise
    runner.main()
