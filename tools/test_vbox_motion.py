import argparse
import io
import json
import time
from pathlib import Path
from PIL import Image, ImageChops
import win32com.client

ROOT = Path(__file__).resolve().parents[1]
VM = 'YuanxiangOS-VBox-Performance'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--label', default='software-baseline')
    parser.add_argument('--rate', type=int, default=120)
    args = parser.parse_args()
    assert 30 <= args.rate <= 200
    output = ROOT / 'build' / 'vbox-motion' / args.label
    output.mkdir(parents=True, exist_ok=True)
    serial = ROOT / 'build/vbox-performance-serial.log'
    vbox = win32com.client.Dispatch('VirtualBox.VirtualBox')
    session = win32com.client.Dispatch('VirtualBox.Session')
    machine = vbox.FindMachine(VM)
    machine.LockMachine(session, 1)
    try:
        console = session.Console
        mouse = console.Mouse
        display = console.Display
        def capture(name):
            data = display.TakeScreenShotToArray(0, 1920, 1080, 0x20474e50)
            image = Image.open(io.BytesIO(bytes(data))).convert('RGB')
            image.save(output / (name + '.png'))
            return image
        def event(dx=0, dy=0, buttons=0):
            mouse.PutMouseEvent(dx, dy, 0, 0, buttons)
        def move(dx,dy,buttons=0):
            while dx or dy:
                sx=max(-60,min(60,dx))
                sy=max(-60,min(60,dy))
                event(sx,sy,buttons)
                dx-=sx
                dy-=sy
                time.sleep(0.035)
        desktop=capture('desktop')
        assert desktop.size==(1920,1080)
        # Establish a known cursor location using screen-edge clamping.
        for _ in range(40):
            event(-100,-100)
            time.sleep(0.015)
        move(960,540)
        time.sleep(0.5)
        start_offset=len(serial.read_text(errors='replace'))
        start=time.perf_counter()
        for i in range(args.rate*4):
            event(12 if (i//(args.rate//2))%2==0 else -12,0)
            target=start+(i+1)/args.rate
            time.sleep(max(0,target-time.perf_counter()))
        cursor_elapsed=time.perf_counter()-start
        time.sleep(0.5)
        capture('cursor_stress')
        # Reset position before opening Counter from the Dock.
        for _ in range(40):
            event(-100,-100)
            time.sleep(0.015)
        move(960,1028)
        event(buttons=1)
        time.sleep(0.15)
        event()
        time.sleep(2)
        opened=capture('window_opened')
        region=(750,340,1170,680)
        assert ImageChops.difference(desktop.crop(region),opened.crop(region)).getbbox(), 'Counter did not open'
        move(0,-658)
        time.sleep(0.3)
        before=capture('before_drag')
        event(buttons=1)
        time.sleep(0.2)
        start=time.perf_counter()
        for i in range(args.rate*4):
            dx=12 if (i//(args.rate//2))%2==0 else -12
            event(dx,0,1)
            target=start+(i+1)/args.rate
            time.sleep(max(0,target-time.perf_counter()))
        drag_elapsed=time.perf_counter()-start
        during=capture('during_drag')
        move(120,80,1)
        time.sleep(0.2)
        event()
        time.sleep(0.5)
        after=capture('after_drag')
        changed=ImageChops.difference(before,after).getbbox()
        assert changed is not None and changed[2]-changed[0]>100,'Window movement not observed'
        result={'requested_input_hz':args.rate,'cursor_test_seconds':cursor_elapsed,'drag_test_seconds':drag_elapsed,'final_changed_bbox':changed}
        print(json.dumps(result,indent=2))
        (output/'metrics.json').write_text(json.dumps(result,indent=2))
        text=serial.read_text(errors='replace')
        (output/'serial.log').write_text(text,encoding='utf-8')
        for line in text[start_offset:].splitlines():
            if 'GUI-PERF' in line or 'FAILED' in line:
                print(line)
        assert 'SELF TEST FAILED' not in text
        print('PASS: VirtualBox mouse and long-distance drag endpoint checks')
    finally:
        session.UnlockMachine()


if __name__=='__main__':
    main()
