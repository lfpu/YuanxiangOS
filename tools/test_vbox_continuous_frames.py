import argparse
import io
import json
import math
import threading
import time
from pathlib import Path
import pythoncom
import win32com.client
import numpy as np
from PIL import Image

ROOT=Path(__file__).resolve().parents[1]
VM='YuanxiangOS-VBox-Performance'


def connect():
    vbox=win32com.client.Dispatch('VirtualBox.VirtualBox')
    machine=vbox.FindMachine(VM)
    session=win32com.client.Dispatch('VirtualBox.Session')
    machine.LockMachine(session,1)
    return session


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--label',required=True)
    parser.add_argument('--rate',type=int,default=120)
    parser.add_argument('--capture-format',choices=('png','bgr0'),default='bgr0')
    args=parser.parse_args()
    assert 30<=args.rate<=200
    output=ROOT/'build/vbox-motion'/args.label
    output.mkdir(parents=True,exist_ok=True)
    session=connect()
    frames=[]
    errors=[]
    stop=threading.Event()
    ready=threading.Event()
    worker=None
    try:
        mouse=session.Console.Mouse
        def event(dx=0,dy=0,b=0):
            mouse.PutMouseEvent(dx,dy,0,0,b)
        def move(dx,dy):
            while dx or dy:
                sx=max(-60,min(60,dx)); sy=max(-60,min(60,dy))
                event(sx,sy); dx-=sx; dy-=sy
                time.sleep(0.035)
        for _ in range(40):
            event(-100,-100); time.sleep(0.015)
        move(960,1028)
        event(b=1); time.sleep(0.15); event(); time.sleep(2)
        move(0,-658); time.sleep(0.3)
        event(b=1); time.sleep(0.3)

        def capture_loop():
            pythoncom.CoInitialize()
            capture_session=None
            try:
                capture_session=connect()
                display=capture_session.Console.Display
                ready.set()
                while not stop.is_set() and len(frames)<500:
                    begin=time.perf_counter()
                    if args.capture_format=='bgr0':
                        data=display.TakeScreenShotToArray(0,1920,1080,0x30524742)
                        raw=bytes(data)
                        assert len(raw)==1920*1080*4, f'Unexpected raw screenshot length: {len(raw)}'
                        image=Image.frombytes('RGB',(1920,1080),raw,'raw','BGRX')
                    else:
                        data=display.TakeScreenShotToArray(0,1920,1080,0x20474e50)
                        image=Image.open(io.BytesIO(bytes(data))).convert('RGB')
                    frames.append((time.perf_counter(),image))
                    stop.wait(max(0,0.02-(time.perf_counter()-begin)))
            except Exception as exc:
                errors.append(str(exc)); ready.set()
            finally:
                if capture_session is not None:
                    capture_session.UnlockMachine()
                pythoncom.CoUninitialize()
        worker=threading.Thread(target=capture_loop)
        worker.start()
        assert ready.wait(10),'Capture thread did not initialize'
        assert not errors,errors
        start=time.perf_counter()
        prev_x=prev_y=0
        for i in range(args.rate*5):
            t=i/args.rate
            x=round(260*math.sin(2*math.pi*t))
            y=round(80*math.sin(2*math.pi*t))
            event(x-prev_x,y-prev_y,1)
            prev_x,prev_y=x,y
            time.sleep(max(0,start+(i+1)/args.rate-time.perf_counter()))
        end=time.perf_counter()
        stop.set(); worker.join(15)
        event()
        assert not worker.is_alive(),'Capture thread failed to stop'
        assert not errors,errors
        active=[(stamp,img) for stamp,img in frames if start<=stamp<=end]
        assert len(active)>=10,'Insufficient screen samples'
        # Find the opaque light window surface and inspect row alignment.
        # Exclude the top status bar and Dock. This detects displaced window
        # rows, missing content and obvious horizontally split frames.
        bad=[]; positions=[]; duplicate=0; previous=None
        for index,(stamp,img) in enumerate(active):
            a=np.asarray(img)[100:920,:,:]
            mask=(a[:,:,0]>215)&(a[:,:,1]>215)&(a[:,:,2]>215)
            counts=mask.sum(axis=1)
            rows=np.flatnonzero(counts>280)
            if len(rows)<250:
                bad.append((index,'missing window rows')); img.save(output/f'bad-{index:04}.png'); continue
            lefts=[]
            for row in rows[15:-15]:
                lefts.append(int(np.flatnonzero(mask[row])[0]))
            span=max(lefts)-min(lefts) if lefts else 999
            x=int(np.median(lefts)); y=int(rows[0])+100
            pos=(x,y)
            if previous==pos: duplicate+=1
            previous=pos; positions.append(pos)
            if span>4:
                bad.append((index,f'row alignment spread={span}'))
                img.save(output/f'bad-{index:04}.png')
        intervals=[(active[i][0]-active[i-1][0])*1000 for i in range(1,len(active))]
        metrics={'input_hz':args.rate,'duration_s':end-start,'captured_frames':len(active),'capture_rate':len(active)/(end-start),'duplicate_positions':duplicate,'unique_positions':len(set(positions)),'window_alignment_failures':bad,'capture_interval_p50_ms':float(np.median(intervals)),'capture_interval_p95_ms':float(np.percentile(intervals,95)),'capture_interval_max_ms':max(intervals),'positions':positions}
        (output/'continuous_metrics.json').write_text(json.dumps(metrics,indent=2))
        active[len(active)//2][1].save(output/'motion_middle.png')
        print(json.dumps({k:v for k,v in metrics.items() if k!='positions'},indent=2))
        assert len(set(positions))>8,'Window motion was not captured reliably'
        assert not bad,'Window alignment failures detected'
        print('PASS: sampled VirtualBox window frame integrity')
    finally:
        stop.set()
        if worker is not None and worker.is_alive(): worker.join(15)
        session.UnlockMachine()


if __name__=='__main__':
    main()
