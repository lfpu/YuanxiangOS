"""Verify actual native wallpaper motion and manual power controls in QEMU."""
import time
from PIL import ImageChops
import test_yuanxiang_visual_qemu as visual
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(2)
    initial = gui.capture(qmp, 'wallpaper-initial')
    width, height = initial.size
    region = (width//3, height//2, width*2//3, height*4//5)

    def move(x,y):
        for _ in range(max(width,height)//60+8):
            qmp.move(-60,-60)
            time.sleep(0.035)
        while x or y:
            dx,dy=min(x,60),min(y,60)
            qmp.move(dx,dy)
            x-=dx
            y-=dy
            time.sleep(0.035)
        time.sleep(0.2)

    def click(button):
        for down in (True,False):
            qmp.execute('input-send-event', {'events': [
                {'type':'btn','data':{'button':button,'down':down}}]})
            time.sleep(0.15 if down else 0.5)

    def action(row):
        move(100,150)
        click('right')
        move(150,170+28*row)
        click('left')
        move(0,0)
        time.sleep(2)

    def capture(name):
        return gui.capture(qmp,name).crop(region).convert('RGB')

    def changed(a,b):
        return ImageChops.difference(a,b).getbbox() is not None

    def verify_motion(name):
        time.sleep(5)
        a=capture(name+'-a')
        time.sleep(12)
        b=capture(name+'-b')
        assert changed(a,b), name+': no native wallpaper movement observed'
        print('PASS: '+name+' native wallpaper motion',flush=True)

    def verify_static(name):
        a=capture(name+'-a')
        time.sleep(8)
        b=capture(name+'-b')
        assert not changed(a,b), name+': wallpaper changed while paused'
        print('PASS: '+name+' native static wallpaper',flush=True)

    move(0,0)
    verify_motion('rice-paper')
    action(3)
    verify_static('motion-off')
    action(3)
    verify_motion('motion-resumed')
    action(4)
    verify_static('low-power')
    action(2)
    verify_static('ink-night-low-power')
    action(4)
    verify_motion('ink-night')
    assert process.poll() is None
    print('PASS: native wallpaper motion and power controls',flush=True)


if __name__ == '__main__':
    visual.exercise=exercise
    visual.main()
