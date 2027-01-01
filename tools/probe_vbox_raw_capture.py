import time
import io
import statistics
import win32com.client
from PIL import Image


def main():
    vbox=win32com.client.Dispatch('VirtualBox.VirtualBox')
    machine=vbox.FindMachine('YuanxiangOS-VBox-Performance')
    session=win32com.client.Dispatch('VirtualBox.Session')
    machine.LockMachine(session,1)
    try:
        display=session.Console.Display
        reference=Image.open(io.BytesIO(bytes(display.TakeScreenShotToArray(0,1920,1080,0x20474e50)))).convert('RGB')
        for name,fmt in (('BGR0',0x30524742),('BGRA',0x41524742),('RGBA',0x41424752)):
            try:
                samples=[]
                for _ in range(10):
                    begin=time.perf_counter()
                    data=bytes(display.TakeScreenShotToArray(0,1920,1080,fmt))
                    samples.append((time.perf_counter()-begin)*1000)
                print(name,'length=',len(data),'median_ms=',statistics.median(samples))
                if len(data)==1920*1080*4:
                    raw=Image.frombytes('RGB',(1920,1080),data,'raw','RGBX' if name=='RGBA' else 'BGRX')
                    print('Reference pixels:',reference.getpixel((20,100)),reference.getpixel((1800,900)))
                    print('Raw pixels:',raw.getpixel((20,100)),raw.getpixel((1800,900)))
            except Exception as exc:
                print(name,'unavailable:',exc)
    finally:
        session.UnlockMachine()


if __name__=='__main__':
    main()
