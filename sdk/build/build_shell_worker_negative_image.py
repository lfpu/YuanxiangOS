"""Package an isolated same-name ShellWorker identity rejection image."""
import argparse
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/shell-worker-negative'
APPS = ROOT / 'build/applications/x86_64'


def main():
    global WORK, APPS
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--registry', action='store_true', help='Use existing isolated Registry build without rebuilding production artifacts')
    args = parser.parse_args()
    if args.registry:
        base = ROOT / 'build/unified-runtime/registry'
        WORK = base / 'shell-worker-negative'
        APPS = base / 'applications'
        kernel = base / 'kernel/kernel.bin'
        assert kernel.is_file()
        assert (ROOT / 'build/toolchain/efi.img').is_file()
    else:
        subprocess.run(['make', '-f', 'Makefile.x86_64', 'all', 'apps', 'efi-image'], cwd=ROOT, check=True)
        kernel = ROOT / 'build/x86_64/kernel.bin'
    WORK.mkdir(parents=True, exist_ok=True)
    original = APPS / 'ShellWorker.gapp'
    source = original.read_bytes()
    kernel_digest = hashlib.sha256(kernel.read_bytes()).digest()
    assert source[:7] == b'\x7fELF\x02\x01\x01'
    modified = bytearray(source)
    modified[9] ^= 1
    assert len(source) == len(modified)
    assert hashlib.sha256(source).digest() != hashlib.sha256(modified).digest()
    worker = WORK / 'ShellWorker.gapp'
    worker.write_bytes(modified)
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    config = WORK / 'headless.cfg'
    config.write_text(template.replace('set default=0', 'set default=5', 1).replace('set timeout=3', 'set timeout=0', 1), encoding='utf-8')
    applications = [APPS / (name + '.gapp') for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService')]
    applications.append(worker)
    command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
               '--kernel', str(kernel), '--grub', str(config),
               '--efi-image', 'build/toolchain/efi.img', '--output', str(WORK / 'headless.iso')]
    command.extend(str(path) for path in applications)
    subprocess.run(command, cwd=ROOT, check=True)
    assert original.read_bytes() == source
    assert hashlib.sha256(kernel.read_bytes()).digest() == kernel_digest
    print('[PASS] Isolated modified ShellWorker packaged; production kernel and application unchanged')
    print('WARNING: negative acceptance fixture only; never distribute or deploy')


if __name__ == '__main__':
    main()
