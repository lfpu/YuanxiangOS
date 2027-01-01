import io
import time
from pathlib import Path
from PIL import Image, ImageChops
import win32com.client

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/x86_64-lwip-ssh-service-fixture/virtualbox'
VM = 'YuanxiangOS-Terminal-Fixture'


def main():
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument('--vm', required=True)
    parser.add_argument('--work', required=True, type=Path)
    parser.add_argument('--serial', type=Path, required=True)
    parser.add_argument('--width', type=int, default=1024)
    parser.add_argument('--height', type=int, default=768)
    args = parser.parse_args()
    global VM, WORK
    VM = args.vm
    WORK = args.work.resolve()
    WORK.mkdir(parents=True, exist_ok=True)
    serial = args.serial.resolve()
    vbox = win32com.client.Dispatch('VirtualBox.VirtualBox')
    session = win32com.client.Dispatch('VirtualBox.Session')
    machine = vbox.FindMachine(VM)
    machine.LockMachine(session, 1)
    try:
        console = session.Console
        mouse = console.Mouse
        keyboard = console.Keyboard
        display = console.Display
        width, height = args.width, args.height
        baseline = serial.read_text(errors='replace')
        def wait(marker, timeout=15):
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                if marker in serial.read_text(errors='replace')[len(baseline):]:
                    return
                time.sleep(0.1)
            raise RuntimeError('Missing guest marker: ' + marker)
        def capture(name):
            data = display.TakeScreenShotToArray(0, width, height, 0x20474e50)
            image = Image.open(io.BytesIO(bytes(data))).convert('RGB')
            image.save(WORK / (name + '.png'))
            return image
        def move(dx, dy):
            while dx or dy:
                sx = max(-60, min(60, dx))
                sy = max(-60, min(60, dy))
                mouse.PutMouseEvent(sx, sy, 0, 0, 0)
                dx -= sx
                dy -= sy
                time.sleep(0.035)
        keys = {'a':30,'b':48,'c':46,'d':32,'e':18,'f':33,'g':34,'h':35,'i':23,'j':36,'k':37,'l':38,'m':50,'n':49,'o':24,'p':25,'q':16,'r':19,'s':31,'t':20,'u':22,'v':47,'w':17,'x':45,'y':21,'z':44,' ':57}
        def key(code):
            keyboard.PutScancode(code)
            keyboard.PutScancode(code | 128)
            time.sleep(0.08)
        def command(text):
            for ch in text:
                key(keys[ch])
            key(28)
            time.sleep(0.3)
        desktop = capture('terminal-desktop-before')
        for _ in range(24):
            mouse.PutMouseEvent(-100, -100, 0, 0, 0)
            time.sleep(0.04)
        # Current Pacific dock contains five icons, with Terminal at index 3.
        # Match the current non-compact dock geometry rather than the old fixture.
        dock_left = (width - (12 + 5 * 76)) // 2
        move(dock_left + 6 + 3 * 76 + 38, height - 48)
        time.sleep(0.3)
        capture('terminal-before-click')
        mouse.PutMouseEvent(0, 0, 0, 0, 1)
        time.sleep(0.15)
        mouse.PutMouseEvent(0, 0, 0, 0, 0)
        wait('[TERMINAL] CPL3 START PASS')
        wait('[SDK] FIRST FRAME PASS')
        opened = capture('terminal-window-opened')
        for text in ('help', 'version', 'netstat', 'free', 'ps', 'pwd', 'ls'):
            command(text)
        result = capture('terminal-commands')
        assert ImageChops.difference(opened, result).getbbox(), 'Terminal output did not change'
        command('exit')
        wait('[USERAPP] TERMINAL MEMORY RECLAIM PASS')
        wait('[USERAPP] TERMINAL PROCESS RECLAIMED')
        capture('terminal-window-closed')
        print('[PASS] VirtualBox Terminal launch, rendering, keyboard input, exit and resource reclamation')
    finally:
        session.UnlockMachine()


if __name__ == '__main__':
    main()
