"""Verify Windows SDK applications over authenticated Headless SSH using disposable identities."""
import argparse
import hashlib
import socket
import struct
import subprocess
import tempfile
import time
from pathlib import Path
from cryptography.hazmat.primitives.asymmetric import ed25519
from cryptography.hazmat.primitives.serialization import Encoding, PrivateFormat, PublicFormat, NoEncryption
from test_runtime_ssh import ROOT, private_key, restrict_private_file, wsl_path

WORK = ROOT / 'build/developer-sdk/runtime'
BASE_APPS = ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService')
NATIVE_APPS = ('Hello-cli', 'Hello-gui', 'Hello-dual-mode', 'Hello-service')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    deployment = ROOT / 'build/ssh-deployment'
    production = [ROOT / 'build/applications/x86_64' / (name + '.xap') for name in BASE_APPS]
    native = [WORK / 'native-apps' / (name + '.xap') for name in NATIVE_APPS]
    kernel = ROOT / 'build/x86_64/kernel.bin'
    protected = [kernel, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', deployment / 'test/yuanxiangos-hybrid-private.iso', *production, *native]
    before = {path: digest(path) for path in protected}
    with tempfile.TemporaryDirectory(prefix='developer-sdk-acceptance-', dir=deployment) as directory:
        directory = Path(directory)
        client = directory / 'client_key'
        authorized = private_key(client)
        denied = directory / 'denied_key'
        private_key(denied)
        host = ed25519.Ed25519PrivateKey.generate()
        raw_public = lambda key: key.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
        config = directory / 'ssh-config.bin'
        config.write_bytes(struct.pack('<II', 1, 2222) + raw_public(authorized) + host.private_bytes(Encoding.Raw, PrivateFormat.Raw, NoEncryption()) + raw_public(host))
        restrict_private_file(config)
        grub = directory / 'headless.cfg'
        template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
        grub.write_text(template.replace('set default=0', 'set default=5', 1).replace('set timeout=3', 'set timeout=0', 1), encoding='utf-8')
        image = directory / 'headless-private.iso'
        command = ['wsl', '-d', 'Ubuntu', '-e', 'python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', wsl_path(kernel), '--grub', wsl_path(grub), '--output', wsl_path(image), '--ssh-config', wsl_path(config)]
        command += [wsl_path(path) for path in production + native]
        subprocess.run(command, cwd=ROOT, check=True, timeout=300)
        restrict_private_file(image)
        with socket.socket() as listener:
            listener.bind(('127.0.0.1', 0))
            port = listener.getsockname()[1]
        known_hosts = directory / 'known_hosts'
        known_hosts.write_bytes(f'[127.0.0.1]:{port} '.encode() + host.public_key().public_bytes(Encoding.OpenSSH, PublicFormat.OpenSSH) + b'\n')
        serial = WORK / 'developer-sdk-headless-ssh.log'
        serial.write_bytes(b'')
        qemu = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1', '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-vga', 'none', '-monitor', 'none', '-serial', 'file:' + str(serial), '-no-reboot', '-netdev', f'user,id=net0,hostfwd=tcp:127.0.0.1:{port}-:2222', '-device', 'e1000,netdev=net0']
        with (WORK / 'developer-sdk-headless-ssh.stderr.log').open('wb') as stderr:
            guest = subprocess.Popen(qemu, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 90
                while time.monotonic() < deadline:
                    assert guest.poll() is None, 'Guest exited before runtime startup'
                    text = serial.read_text(errors='replace')
                    if all(marker in text for marker in ('[INIT] SERVICE REGISTRY SEALED', '[RUNTIME] READY HEADLESS', '[LWIP] IPv4 address=')):
                        break
                    time.sleep(0.2)
                else:
                    raise AssertionError('Headless network runtime not ready')

                def ssh(command, identity=client):
                    return subprocess.run(['ssh.exe', '-F', 'NUL', '-T', '-p', str(port), '-i', str(identity), '-o', 'BatchMode=yes', '-o', 'IdentitiesOnly=yes', '-o', 'IdentityAgent=none', '-o', 'StrictHostKeyChecking=yes', '-o', 'UserKnownHostsFile=' + str(known_hosts), '-o', 'GlobalKnownHostsFile=NUL', '-o', 'ConnectTimeout=4', 'yuanxiang@127.0.0.1', command], stdin=subprocess.DEVNULL, capture_output=True, timeout=20)

                deadline = time.monotonic() + 30
                while True:
                    result = ssh('version')
                    if result.returncode == 0 and b'YuanxiangOS' in result.stdout:
                        break
                    assert time.monotonic() < deadline, result.stderr
                    time.sleep(1)
                for command, expected in (('hello-cli', b'Hello from YuanxiangOS CLI\n'), ('hello-dual-mode', b'[DEVELOPER-SDK] DUAL CLI PASS\n'), ('/Applications/Hello-cli.xap', b'Hello from YuanxiangOS CLI\n')):
                    result = ssh(command)
                    assert result.returncode == 0 and result.stdout == expected and not result.stderr, (command, result.returncode, result.stdout, result.stderr)
                    print('[PASS] Headless SSH exact native application output:', command, flush=True)
                for command in ('hello-gui', '/Applications/Hello-service.xap'):
                    result = ssh(command)
                    assert result.returncode != 0, (command, result.stdout, result.stderr)
                    print('[PASS] Remote unauthorized execution denied:', command, flush=True)
                result = ssh('version', denied)
                assert result.returncode != 0 and b'Permission denied (publickey)' in result.stderr, result.stderr
                result = ssh('service list')
                assert result.returncode != 0 and b'Service management permission denied.' in result.stdout
                result = ssh('hello-cli')
                assert result.returncode == 0 and result.stdout == b'Hello from YuanxiangOS CLI\n'
                text = serial.read_text(errors='replace')
                for marker in ('[FB] READY', '[DEVELOPER-SDK] SERVICE RING3 PASS', 'MEMORY RECLAIM FAILED', 'SELF TEST FAILED'):
                    assert marker not in text, marker
                assert guest.poll() is None
                print('[PASS] Headless isolation, strict SSH authentication, denied management and subsequent CLI recovery', flush=True)
            finally:
                if guest.poll() is None:
                    guest.terminate()
                    try:
                        guest.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        guest.kill()
                        guest.wait(timeout=5)
    assert {path: digest(path) for path in protected} == before, 'Protected artifact changed'
    print('[PASS] Disposable private SSH deployment removed; protected production artifacts unchanged', flush=True)


if __name__ == '__main__':
    main()
