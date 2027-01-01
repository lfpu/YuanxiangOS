"""Package an isolated executable identity rejection fixture.

Preserve the production kernel and application artifacts. The test copy
retains its name, manifest, App ID and all executable bytes, but changes
its complete-file digest by modifying a reserved ELF identification byte.
"""
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/capability-negative'


def main():
    subprocess.run(['make', '-f', 'Makefile.x86_64', 'all', 'apps', 'efi-image'], cwd=ROOT, check=True)
    WORK.mkdir(parents=True, exist_ok=True)
    apps = ROOT / 'build/applications/x86_64'
    original = apps / 'Terminal.xap'
    source = original.read_bytes()
    # Change a non-loaded ELF header byte instead of changing file size.
    # EI_PAD[0] is reserved and not part of any instruction or manifest.
    assert source[:7] == b'\x7fELF\x02\x01\x01'
    modified = bytearray(source)
    modified[9] ^= 1
    assert len(source) == len(modified)
    assert hashlib.sha256(source).digest() != hashlib.sha256(modified).digest()
    terminal = WORK / 'Terminal.xap'
    terminal.write_bytes(modified)
    config = WORK / 'desktop.cfg'
    text = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    text = text.replace('set timeout=3', 'set timeout=0', 1)
    lines = text.splitlines(keepends=True)
    changed = 0
    for i, line in enumerate(lines):
        if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
            lines[i] = line.replace(';', ' yuanxiangos.runtime_probe=1 yuanxiangos.irq=apic;', 1)
            changed += 1
    assert changed == 2
    config.write_text(''.join(lines), encoding='utf-8')
    applications = [apps / (name + '.xap') for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo')]
    applications.extend((terminal, apps / 'SSHService.xap', apps / 'ShellWorker.xap'))
    command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
               '--kernel', 'build/x86_64/kernel.bin', '--grub', str(config),
               '--efi-image', 'build/toolchain/efi.img', '--output', str(WORK / 'desktop.iso')]
    command.extend(str(path) for path in applications)
    subprocess.run(command, cwd=ROOT, check=True)
    assert original.read_bytes() == source
    print('[PASS] Isolated same-size modified Terminal fixture packaged; production artifact unchanged')
    print('WARNING: authorization rejection fixture, never distribute or deploy')


if __name__ == '__main__':
    main()
