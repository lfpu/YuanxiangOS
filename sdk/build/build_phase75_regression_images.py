"""Package current ordinary kernels in an independent Phase 7.5 directory."""
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase75-regression'
APPS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker', 'HTTPService')
FORBIDDEN = (
    b'[UPDATE-FIXTURE]', b'[UPDATE-STORAGE-FIXTURE]', b'[UPDATE-EXECUTION-FIXTURE]',
    b'[WEB-MANAGEMENT-FIXTURE]', b'[TLS-RUNTIME-PROBE]', b'[BLOCK-WRITE-FIXTURE]',
    b'[SMP-SYNC-FIXTURE]', b'[STORAGE-IRQ-FIXTURE]', b'[STORAGE-WAIT-FIXTURE]',
    b'[IDLE-ONE-SHOT-FIXTURE]', b'[WATCHDOG-FAULT]', b'[CLOCK-FAULT]',
    b'[CLOCK-EVENT-FAULT]', b'[VIRTIO-RESET-FAULT]', b'[VIRTIO-LIFECYCLE-FAULT]',
    b'[E1000-LIFECYCLE-FAULT]', b'[NETIRQ-FAULT]', b'[VIRTIO-NET-IRQ-FAULT]',
    b'[PCI-CHANGE-FIXTURE]', b'[MSI-PROBE]',
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    applications = [ROOT / 'build/applications/x86_64' / (name + '.xap') for name in APPS]
    protected = [ROOT / 'build/x86_64/kernel.bin', ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', *applications]
    before = {path: digest(path) for path in protected}
    for name in ('kernel', 'kernel-no-lwip'):
        kernel = WORK / name / 'kernel.bin'
        data = kernel.read_bytes()
        for marker in FORBIDDEN:
            assert marker not in data, (kernel, marker)
        symbols = subprocess.check_output(['nm', '-C', str(kernel)], text=True)
        for symbol in ('yuanxiangos_update_ed25519_verify', 'UpdateExecutionFixture::',
                       'UpdateStorageFixture::', 'UpdateFixture::', 'WebManagementFixture::'):
            assert symbol not in symbols, (kernel, symbol)
        assert not subprocess.check_output(['nm', '-u', str(kernel)], text=True).strip()
        subprocess.run(['grub-file', '--is-x86-multiboot2', str(kernel)], check=True)
        print('PASS: ordinary kernel isolation, resolved symbols and Multiboot2:', name, flush=True)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    for mode, entry in (('desktop', 0), ('headless', 5)):
        text = template.replace('set default=0', 'set default=' + str(entry), 1)
        text = text.replace('set timeout=3', 'set timeout=0', 1)
        lines = []
        modified = 0
        for line in text.splitlines(keepends=True):
            if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                line = line.replace(';', ' yuanxiangos.runtime_probe=1;', 1)
                modified += 1
            lines.append(line)
        assert modified == 2
        config = WORK / (mode + '.cfg')
        config.write_text(''.join(lines), encoding='utf-8')
        subprocess.run(['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                        '--kernel', str(WORK / 'kernel/kernel.bin'), '--grub', str(config),
                        '--output', str(WORK / (mode + '.iso')),
                        '--efi-image', 'build/toolchain/efi.img', *map(str, applications)], cwd=ROOT, check=True)
    assert before == {path: digest(path) for path in protected}, 'Protected artifacts changed'
    print('PASS: Phase 7.5 hybrid regression images; 10 protected artifacts unchanged', flush=True)


if __name__ == '__main__':
    main()
