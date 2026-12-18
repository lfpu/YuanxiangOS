import win32com.client


def main():
    vbox = win32com.client.Dispatch('VirtualBox.VirtualBox')
    session = win32com.client.Dispatch('VirtualBox.Session')
    machine = vbox.FindMachine('test')
    print('COM API available')
    print('VirtualBox version:', vbox.Version)
    print('Machine:', machine.Name)
    print('State:', machine.State)
    print('Memory:', machine.MemorySize)
    print('Session object available:', session is not None)


if __name__ == '__main__':
    main()
