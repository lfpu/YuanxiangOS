"""Verify native wallpaper suspension under a real Ring3 CPU workload."""
import time
from PIL import ImageChops
import test_yuanxiang_visual_qemu as visual
import test_apic_input_qemu as gui


def exercise(qmp, serial, process):
    gui.wait_marker(serial, '[RUNTIME] READY DESKTOP', process, timeout=90)
    time.sleep(5)
    width,height=gui.capture(qmp,'load-desktop').size
    region=(width//3,height*3//4,width*2//3,height-100)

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

    def capture(name):
        return gui.capture(qmp,name).crop(region).convert('RGB')

    def changed(a,b):
        return ImageChops.difference(a,b).getbbox() is not None

    move(0,0)
    time.sleep(5)
    a=capture('idle-before-a')
    time.sleep(12)
    assert changed(a,capture('idle-before-b')), 'No animation before workload'
    print('PASS: wallpaper animates before CPU workload',flush=True)
    x=(width-(12+5*76))//2+6+3*76+38
    move(x,height-48)
    qmp.button(True)
    time.sleep(0.15)
    qmp.button(False)
    gui.wait_marker(serial,'[TERMINAL] CPL3 START PASS',process)
    gui.wait_marker(serial,'[SDK] FIRST FRAME PASS',process)
    time.sleep(1)
    gui.capture(qmp,'terminal-new-brand')
    baseline=len(serial.read_text(errors='replace'))
    qmp.command('stdio-probe Z')
    # ForegroundClient emits lifecycle markers only after execution ends.
    # Successful cancellation with exit status 130 below proves the job was live.
    time.sleep(2)
    assert process.poll() is None
    assert '[FOREGROUND] LAUNCH REJECTED' not in serial.read_text(errors='replace')[baseline:]
    move(0,0)
    time.sleep(4)
    a=capture('high-load-a')
    time.sleep(12)
    b=capture('high-load-b')
    assert not changed(a,b), 'Wallpaper continued changing during CPU workload'
    assert '[FOREGROUND] COMPLETED' not in serial.read_text(errors='replace')[baseline:]
    print('PASS: wallpaper static during live Ring3 CPU workload',flush=True)
    qmp.execute('send-key',{'keys':[{'type':'qcode','data':'ctrl'},{'type':'qcode','data':'c'}],'hold-time':100})
    gui.wait_marker(serial,'[FOREGROUND] CANCELLED',process,baseline=baseline)
    gui.wait_marker(serial,'[FOREGROUND] EXIT STATUS 130',process,baseline=baseline)
    time.sleep(6)
    a=capture('recovered-a')
    time.sleep(12)
    assert changed(a,capture('recovered-b')), 'Wallpaper did not resume after workload cancellation'
    assert process.poll() is None
    print('PASS: native wallpaper resumes after CPU workload is cancelled',flush=True)


if __name__=='__main__':
    visual.exercise=exercise
    visual.main()
