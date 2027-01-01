"""Isolated VirtualBox boot regression; never modify an existing VM."""
import argparse
import subprocess
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance'


def run_case(vbox, mode, efi):
    label = mode + '-' + ('uefi' if efi else 'bios')
    vm = 'YuanxiangOS-Runtime-' + uuid.uuid4().hex[:12]
    serial = WORK / ('vbox-' + label + '.log')
    serial.write_bytes(b'')
    image = WORK / (mode + '.iso')
    if not image.is_file():
        raise RuntimeError('Missing acceptance image: ' + str(image))
    created = False
    started = False

    def call(*args):
        result = subprocess.run([vbox, *args], capture_output=True, text=True, timeout=45)
        if result.returncode:
            raise RuntimeError('VBoxManage ' + repr(args) + ': ' + result.stderr)
        return result.stdout

    try:
        call('createvm', '--name', vm, '--ostype', 'Other_64', '--basefolder', str(WORK / 'vbox'), '--register')
        created = True
        call('modifyvm', vm, '--memory', '512', '--cpus', '1', '--vram', '128', '--graphicscontroller', 'vboxvga', '--firmware', 'efi64' if efi else 'bios', '--boot1', 'dvd', '--boot2', 'none', '--boot3', 'none', '--boot4', 'none', '--nic1', 'nat', '--nictype1', '82540EM', '--uart1', '0x3f8', '4', '--uartmode1', 'file', str(serial), '--audio-enabled', 'off', '--usb-ohci', 'off', '--usb-ehci', 'off', '--usb-xhci', 'off')
        call('storagectl', vm, '--name', 'IDE', '--add', 'ide')
        call('storageattach', vm, '--storagectl', 'IDE', '--port', '1', '--device', '0', '--type', 'dvddrive', '--medium', str(image))
        call('startvm', vm, '--type', 'headless')
        started = True
        required = ['[MEM] READY', '[PROC] RING3 PASS', '[PROC] TIMER PREEMPTION PASS', '[PROC] RESOURCE RECLAIM PASS', '[USERELF] FILE EXECUTION PASS', '[RUNTIME] READY ' + mode.upper(), '[E1000] 82540EM READY', '[LWIP] IPv4 address=']
        if efi:
            required.append('[BOOT64] Firmware: UEFI x64')
        if mode == 'headless':
            required += ['[BOOT64] Mode: HEADLESS', '[GUIIPC] SELF TEST SKIPPED HEADLESS']
        else:
            required += ['[FB] READY', '[INPUT] Interactive scheduling ACTIVE']
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            text = serial.read_text(errors='replace')
            if all(marker in text for marker in required):
                break
            if 'SELF TEST FAILED' in text:
                raise RuntimeError('Guest self-test failed: ' + str(serial))
            time.sleep(0.25)
        else:
            raise RuntimeError(label + ' missing: ' + repr([m for m in required if m not in text]))
        time.sleep(3)
        text = serial.read_text(errors='replace')
        assert 'SELF TEST FAILED' not in text
        assert '[SSH-SERVICE] LISTENING' not in text
        if mode == 'headless':
            assert '[FB] READY' not in text
        else:
            call('controlvm', vm, 'screenshotpng', str(WORK / ('vbox-' + label + '.png')))
            # Reuse the original Terminal interaction test against this
            # disposable VM, never against a hard-coded existing machine.
            import sys
            import shutil
            from PIL import Image
            interaction = WORK / ('interaction-' + label)
            interaction.mkdir(parents=True, exist_ok=True)
            with Image.open(WORK / ('vbox-' + label + '.png')) as screenshot:
                width, height = screenshot.size
            shutil.copyfile(serial, interaction / 'terminal-serial.log')
            # The interaction script must observe the live serial file.
            subprocess.run([sys.executable, str(ROOT / 'tools/test_vbox_terminal.py'), '--vm', vm, '--work', str(interaction), '--serial', str(serial), '--width', str(width), '--height', str(height)], check=True, timeout=90)
        assert 'VMState="running"' in call('showvminfo', vm, '--machinereadable')
        print('[PASS] VirtualBox', label, flush=True)
    finally:
        if started:
            try:
                call('controlvm', vm, 'poweroff')
            except RuntimeError as error:
                print('[CLEANUP WARNING]', error, flush=True)
        if created:
            call('unregistervm', vm, '--delete')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vbox', required=True)
    parser.add_argument('--firmware', choices=('bios', 'uefi', 'both'), default='both')
    args = parser.parse_args()
    for efi in (False, True) if args.firmware == 'both' else (args.firmware == 'uefi',):
        for mode in ('desktop', 'headless'):
            run_case(args.vbox, mode, efi)


if __name__ == '__main__':
    main()
