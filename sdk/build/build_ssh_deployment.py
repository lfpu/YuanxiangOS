"""Build an explicitly provisioned private GraphOS SSH image under WSL."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--name', default='test')
    parser.add_argument('--hybrid', action='store_true')
    args = parser.parse_args()
    if not args.name or not all(c.isascii() and (c.isalnum() or c in '-_') for c in args.name):
        parser.error('Invalid deployment name')
    directory = Path('build/ssh-deployment') / args.name
    config = directory / 'ssh-config.bin'
    if not (ROOT / config).is_file():
        parser.error('Deployment not provisioned. Run provision_ssh.py with your client public key first.')
    flags = ['LWIP_EXPERIMENTAL=1', 'LWIP_USER_PROBE=0', 'LWIP_TCP_TEST=0', 'LWIP_SERVER_PROBE=0', 'LWIP_CRYPTO_PROBE=0', 'LWIP_SSH_SERVICE_FIXTURE=0', 'LWIP_SSH_HANDSHAKE_PROBE=0', 'LWIP_SSH_LOGIN_PROBE=0', 'LWIP_SSH_MULTI_PROBE=0', 'LWIP_SSH_CONFIG_PROBE=0', 'LWIP_SSH_UNPROVISIONED_PROBE=0']
    subprocess.run(['python3', 'sdk/build/ensure_lwip.py'], cwd=ROOT, check=True)
    targets = ['all', 'apps'] + (['efi-image'] if args.hybrid else [])
    subprocess.run(['make', '-f', 'Makefile.x86_64', *flags, '-j4', *targets], cwd=ROOT, check=True)
    output = directory / ('graphos-hybrid-private.iso' if args.hybrid else 'graphos-private.iso')
    command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', 'build/x86_64/kernel.bin', '--grub', 'bootloader/grub64.cfg', '--ssh-config', str(config), '--output', str(output)]
    if args.hybrid:
        command.extend(['--efi-image', 'build/toolchain/efi.img'])
    command.extend('build/applications/x86_64/' + name + '.gapp' for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService'))
    subprocess.run(command, cwd=ROOT, check=True)
    print('[PASS] Private deployment ISO:', output)
    print('[WARNING] Contains private host key material. Restrict filesystem access and never distribute this image.')


if __name__ == '__main__':
    main()
