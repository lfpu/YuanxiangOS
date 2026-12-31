"""Compare boot memory requirements in disposable VirtualBox VMs."""
import argparse
import subprocess
import time
import uuid
from pathlib import Path


def run_case(vbox, image, work, memory):
    vm = 'Yuanxiang-BootMemory-' + uuid.uuid4().hex[:10]
    directory = work / str(memory)
    directory.mkdir(parents=True, exist_ok=True)
    serial = directory / 'serial.log'
    serial.write_bytes(b'')
    created = started = False

    def call(*args):
        result = subprocess.run([vbox, *args], capture_output=True, text=True, timeout=45)
        if result.returncode:
            raise RuntimeError(result.stderr)
        return result.stdout

    try:
        call('createvm', '--name', vm, '--ostype', 'Other_64', '--basefolder', str(directory), '--register')
        created = True
        call('modifyvm', vm, '--memory', str(memory), '--cpus', '1', '--vram', '128', '--graphicscontroller', 'vboxvga', '--firmware', 'bios', '--chipset', 'piix3', '--boot1', 'dvd', '--boot2', 'none', '--boot3', 'none', '--boot4', 'none', '--nic1', 'none', '--uart1', '0x3f8', '4', '--uartmode1', 'file', str(serial), '--audio-enabled', 'off', '--usb-ohci', 'off', '--usb-ehci', 'off', '--usb-xhci', 'off')
        call('storagectl', vm, '--name', 'IDE', '--add', 'ide')
        call('storageattach', vm, '--storagectl', 'IDE', '--port', '1', '--device', '0', '--type', 'dvddrive', '--medium', str(image))
        call('startvm', vm, '--type', 'headless')
        started = True
        deadline = time.monotonic() + 60
        ready = False
        while time.monotonic() < deadline:
            text = serial.read_text(errors='replace')
            if '[RUNTIME] READY DESKTOP' in text:
                ready = True
                break
            if 'SELF TEST FAILED' in text:
                break
            time.sleep(0.25)
        call('controlvm', vm, 'screenshotpng', str(directory / 'screen.png'))
        text = serial.read_text(errors='replace')
        print('RAM:', memory, 'MiB', 'desktop_ready:', ready, 'serial_bytes:', serial.stat().st_size, 'memory_ready:', '[MEM] READY' in text, flush=True)
        print('Evidence:', directory, flush=True)
        return ready
    finally:
        if started:
            call('controlvm', vm, 'poweroff')
        if created:
            call('unregistervm', vm, '--delete')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vbox', required=True)
    parser.add_argument('--iso', required=True, type=Path)
    parser.add_argument('--work', required=True, type=Path)
    parser.add_argument('--memory', nargs='+', type=int, default=[32, 64, 128])
    args = parser.parse_args()
    image = args.iso.resolve()
    assert image.is_file()
    for memory in args.memory:
        run_case(args.vbox, image, args.work.resolve(), memory)


if __name__ == '__main__':
    main()
