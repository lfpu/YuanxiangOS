import win32com.client


def describe(obj, keywords):
    info = obj._oleobj_.GetTypeInfo()
    attr = info.GetTypeAttr()
    for i in range(attr[8]):
        desc = info.GetFuncDesc(i)
        names = info.GetNames(desc[0])
        if any(word.lower() in names[0].lower() for word in keywords):
            print(names)


def main():
    vbox = win32com.client.Dispatch('VirtualBox.VirtualBox')
    machine = vbox.FindMachine('test')
    session = win32com.client.Dispatch('VirtualBox.Session')
    print('Machine interfaces:')
    describe(machine, ('Launch', 'Clone', 'Lock', 'Serial', 'Recording'))
    print('VirtualBox interfaces:')
    describe(vbox, ('CreateMachine', 'RegisterMachine', 'FindMachine'))
    print('Session interfaces:')
    describe(session, ('Console', 'Machine', 'Unlock'))


if __name__ == '__main__':
    main()
