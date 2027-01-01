"""Package isolated FAT32/PCIe removal acceptance images."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/pci-change'
KERNEL = ROOT / 'build/pci-change/x86_64/kernel.bin'
APPLICATIONS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker')


def main():
    subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4',
                    'OUT=build/pci-change/x86_64', 'PCI_CHANGE_FIXTURE=1',
                    'all'], cwd=ROOT, check=True)
    # Keep the kernel OUT override out of recursive application builds.
    subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4', 'apps'],
                   cwd=ROOT, check=True)
    kernel = KERNEL.read_bytes()
    for marker in (b'[PCI-CHANGE-FIXTURE] ACTIVE STORAGE MOUNT AND OPEN FILES PASS',
                   b'[PCI-CHANGE-FIXTURE] STOPPED STORAGE REFERENCES ISOLATED PASS',
                   b'[PCI-CHANGE-FIXTURE] REMOVED STORAGE HANDLES AND MOUNT RECLAIMED PASS'):
        assert marker in kernel, marker
    assert b'[BLOCK-WRITE-FIXTURE]' not in kernel
    WORK.mkdir(parents=True, exist_ok=True)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    assert 'yuanxiangos.storage_removal=' not in template
    for mode, entry in (('desktop', 0), ('headless', 5)):
        text = template.replace('set default=0', 'set default=' + str(entry), 1)
        text = text.replace('set timeout=3', 'set timeout=0', 1)
        lines = text.splitlines(keepends=True)
        modified = 0
        for i, line in enumerate(lines):
            if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                lines[i] = line.replace(';', ' yuanxiangos.runtime_probe=1 yuanxiangos.storage_removal=1;', 1)
                modified += 1
        assert modified == 2
        config = WORK / (mode + '-storage.cfg')
        image = WORK / (mode + '-storage.iso')
        config.write_text(''.join(lines), encoding='utf-8')
        command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                   '--arch', 'x86_64', '--kernel', str(KERNEL),
                   '--grub', str(config), '--output', str(image), '--allow-pci-change']
        command += ['build/applications/x86_64/' + app + '.xap' for app in APPLICATIONS]
        subprocess.run(command, cwd=ROOT, check=True)
    print('[PASS] Isolated storage removal Desktop and Headless images packaged', flush=True)


if __name__ == '__main__':
    main()
