"""Build an explicitly provisioned private YuanxiangOS SSH image under WSL."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--name', default='test')
    parser.add_argument('--hybrid', action='store_true')
    parser.add_argument('--management', choices=('off', 'inspect', 'on'), default='inspect',
                        help='Private SSH management policy: off, read-only inspection (default), or inspection and HTTP lifecycle control')
    parser.add_argument('--output-name', help='Optional alternate private ISO filename ending in -private.iso')
    parser.add_argument('--app', action='append', type=Path, default=[],
                        help='Additional AMD64 .xap application; repeat for each application')
    args = parser.parse_args()
    if not args.name or not all(c.isascii() and (c.isalnum() or c in '-_') for c in args.name):
        parser.error('Invalid deployment name')
    if args.output_name and (Path(args.output_name).name != args.output_name or not args.output_name.endswith('-private.iso') or not all(c.isascii() and (c.isalnum() or c in '-_.') for c in args.output_name)):
        parser.error('Invalid private ISO output filename')
    directory = Path('build/ssh-deployment') / args.name
    config = directory / 'ssh-config.bin'
    if not (ROOT / config).is_file():
        parser.error('Deployment not provisioned. Run provision_ssh.py with your client public key first.')
    if len(args.app) > 6:
        parser.error('At most six additional applications fit alongside nine bundled applications and the private SSH configuration')
    extra_apps = [path.resolve() for path in args.app]
    if any(not path.is_file() or path.suffix.lower() != '.xap' for path in extra_apps):
        parser.error('Additional applications must be existing .xap files')
    reserved_names = {name.lower() + '.xap' for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService')}
    extra_names = [path.name.lower() for path in extra_apps]
    if len(set(extra_names)) != len(extra_names) or reserved_names.intersection(extra_names):
        parser.error('Duplicate or reserved application filename')
    flags = ['LWIP_EXPERIMENTAL=1', 'LWIP_USER_PROBE=0', 'LWIP_TCP_TEST=0', 'LWIP_SERVER_PROBE=0', 'LWIP_CRYPTO_PROBE=0', 'LWIP_SSH_SERVICE_FIXTURE=0', 'LWIP_SSH_HANDSHAKE_PROBE=0', 'LWIP_SSH_LOGIN_PROBE=0', 'LWIP_SSH_MULTI_PROBE=0', 'LWIP_SSH_CONFIG_PROBE=0', 'LWIP_SSH_UNPROVISIONED_PROBE=0']
    subprocess.run(['python3', 'sdk/build/ensure_lwip.py'], cwd=ROOT, check=True)
    targets = ['all', 'apps'] + (['efi-image'] if args.hybrid else [])
    subprocess.run(['make', '-f', 'Makefile.x86_64', *flags, '-j4', *targets], cwd=ROOT, check=True)
    output = directory / (args.output_name or ('yuanxiangos-hybrid-private.iso' if args.hybrid else 'yuanxiangos-private.iso'))
    command = ['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', 'build/x86_64/kernel.bin', '--grub', 'bootloader/grub64.cfg', '--ssh-config', str(config), '--output', str(output), '--ssh-management', args.management]
    print('[INFO] SSH management policy:', args.management, flush=True)
    if args.hybrid:
        command.extend(['--efi-image', 'build/toolchain/efi.img'])
    command.extend('build/applications/x86_64/' + name + '.xap' for name in ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'LogViewer', 'SSHService', 'ShellWorker', 'HTTPService'))
    command.extend(str(path) for path in extra_apps)
    subprocess.run(command, cwd=ROOT, check=True)
    print('[PASS] Private deployment ISO:', output)
    print('[WARNING] Contains private host key material. Restrict filesystem access and never distribute this image.')


if __name__ == '__main__':
    main()
