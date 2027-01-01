import win32com.client


def main():
    vbox = win32com.client.Dispatch('VirtualBox.VirtualBox')
    machine = vbox.FindMachine('YuanxiangOS-VBox-Performance')
    session = win32com.client.Dispatch('VirtualBox.Session')
    machine.LockMachine(session, 1)
    try:
        console = session.Console
        mouse = console.Mouse
        display = console.Display
        print('Mouse interface available:', mouse is not None)
        print('Display interface available:', display is not None)
        print('PutMouseEvent DISPID:', mouse._oleobj_.GetIDsOfNames('PutMouseEvent'))
        print('TakeScreenShotToArray DISPID:', display._oleobj_.GetIDsOfNames('TakeScreenShotToArray'))
        print('GetScreenResolution DISPID:', display._oleobj_.GetIDsOfNames('GetScreenResolution'))
        mouse.PutMouseEvent(20, 10, 0, 0, 0)
        print('Relative mouse event submitted successfully')
    finally:
        session.UnlockMachine()


if __name__ == '__main__':
    main()
