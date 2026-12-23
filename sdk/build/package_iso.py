"""Package GraphOS applications into a GRUB ISO without rebuilding the kernel.
Run under Linux/WSL with grub-mkrescue, grub-script-check and xorriso installed.
"""
import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


import struct
def run(*args):
    subprocess.run([str(a) for a in args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--arch', choices=('i386', 'x86_64'), default='i386')
    parser.add_argument('--kernel', required=True, type=Path)
    parser.add_argument('--grub', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--efi-image', type=Path, help='Append a FAT EFI system partition and EFI El Torito boot entry')
    parser.add_argument('applications', nargs='*', type=Path)
    parser.add_argument('--allow-test-fixture', action='store_true', help='Allow disposable SSH integration-test kernels only; never use for distribution')
    parser.add_argument('--ssh-config', type=Path, help='Explicit private SSH deployment configuration; never use for distributable images')
    args = parser.parse_args()
    ssh_payload = None
    if args.ssh_config:
        deployment_root = Path('build/ssh-deployment').resolve()
        config_path = args.ssh_config.resolve()
        output_path = args.output.resolve()
        if args.arch != 'x86_64' or args.allow_test_fixture:
            parser.error('Private SSH deployment requires a standard AMD64 kernel')
        if deployment_root not in config_path.parents or deployment_root not in output_path.parents:
            parser.error('Private SSH configuration and ISO must remain inside build/ssh-deployment')
        if config_path.parent != output_path.parent:
            parser.error('Configuration and private ISO must belong to the same deployment')
        if not output_path.name.endswith('-private.iso'):
            parser.error('Private deployment ISO filename must end with -private.iso')
        if not any(app.name == 'SSHService.gapp' for app in args.applications):
            parser.error('SSH deployment requires SSHService.gapp')
        ssh_payload = config_path.read_bytes()
        if len(ssh_payload) != 104:
            parser.error('Invalid SSH deployment configuration size')
        version, port = struct.unpack_from('<II', ssh_payload)
        if version != 1 or not 1 <= port <= 65535 or not all(any(ssh_payload[i:i+32]) for i in (8, 40, 72)):
            parser.error('Invalid SSH deployment configuration')
        print('WARNING: private SSH deployment image contains host key material; never distribute or commit', flush=True)
    if not args.kernel.is_file() or not args.kernel.stat().st_size:
        parser.error('Missing kernel image')
    if len(args.applications) > 16:
        parser.error('At most 16 boot applications are supported')
    elf_class, elf_machine = (2, 62) if args.arch == 'x86_64' else (1, 3)
    module_command = 'module2' if args.arch == 'x86_64' else 'module'
    multiboot_check = '--is-x86-multiboot2' if args.arch == 'x86_64' else '--is-x86-multiboot'

    def native_elf(path):
        with path.open('rb') as stream:
            header = stream.read(20)
        return (len(header) == 20 and header[:4] == b'\x7fELF' and
                header[4] == elf_class and header[5] == 1 and
                struct.unpack_from('<H', header, 18)[0] == elf_machine)

    fixture_marker = b'GRAPHOS_TEST_ONLY_SSH_PRIVATE_KEY_V1'
    is_fixture = fixture_marker in args.kernel.read_bytes()
    if is_fixture and not args.allow_test_fixture:
        parser.error('Refusing to package a test kernel containing disposable SSH private key material')
    if args.allow_test_fixture:
        if not is_fixture:
            parser.error('Expected a marked SSH test fixture kernel')
        fixture_root = Path('build/x86_64-lwip-ssh-service-fixture').resolve()
        if fixture_root not in args.output.resolve().parents or fixture_root not in args.kernel.resolve().parents:
            parser.error('SSH test fixture inputs and outputs must remain inside the isolated fixture build directory')
        print('WARNING: disposable SSH test image; do not distribute or deploy', flush=True)
    if not native_elf(args.kernel):
        parser.error(f'Kernel architecture mismatch: {args.kernel}')
    if args.efi_image:
        args.efi_image = args.efi_image.resolve()
        if not args.efi_image.is_file() or not args.efi_image.stat().st_size:
            parser.error('Missing EFI system partition image')
        if args.efi_image.stat().st_size % 512:
            parser.error('EFI image must be aligned to 512-byte sectors')
    names = set()
    for app in args.applications:
        if not re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9_.-]{0,25}\.gapp', app.name):
            parser.error(f'Invalid application filename: {app.name}')
        if app.name.lower() in names:
            parser.error(f'Duplicate application: {app.name}')
        names.add(app.name.lower())
        if not app.is_file() or not 0 < app.stat().st_size <= 4 * 1024 * 1024:
            parser.error(f'Invalid application size or missing file: {app}')
        if not native_elf(app):
            parser.error(f'Application architecture mismatch: {app}')
    config = args.grub.read_text(encoding='utf-8')
    begin = '# GRAPHOS_MODULES_BEGIN'
    end = '# GRAPHOS_MODULES_END'
    if config.count(begin) != 1 or config.count(end) != 1:
        parser.error('Invalid GRUB template markers')
    start = config.index(begin) + len(begin)
    stop = config.index(end)
    if start >= stop:
        parser.error('Invalid GRUB template marker order')
    lines = ['\n                    set app_load_failed=0']
    for app in args.applications:
        lines.extend([
            f'                    if ! {module_command} /boot/apps/{app.name} {app.name}; then',
            '                        set app_load_failed=1',
            f"                        echo 'ERROR: Failed to load {app.name}'",
            '                    fi',
        ])
    if ssh_payload is not None:
        lines.extend([
            ' if ! module2 /boot/private/ssh-config.bin graphos-ssh-config-v1; then',
            ' set app_load_failed=1',
            " echo 'ERROR: Failed to load private SSH configuration'",
            ' fi',
        ])
    lines.extend(['                    if [ "$app_load_failed" = 0 ]; then',
                  '                        boot', '                    fi', '                    '])
    config = config[:start] + '\n'.join(lines) + config[stop:]
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    run('grub-file', multiboot_check, args.kernel)
    with tempfile.TemporaryDirectory(prefix='graphos-package-', dir=output.parent) as tmp:
        work = Path(tmp)
        stage = work / 'iso'
        boot = stage / 'boot'
        (boot / 'grub').mkdir(parents=True)
        (boot / 'apps').mkdir()
        shutil.copyfile(args.kernel, boot / 'kernel.bin')
        (boot / 'grub/grub.cfg').write_text(config, encoding='utf-8')
        files = {'/boot/kernel.bin': boot / 'kernel.bin',
                 '/boot/grub/grub.cfg': boot / 'grub/grub.cfg'}
        if ssh_payload is not None:
            private_config = boot / 'private' / 'ssh-config.bin'
            private_config.parent.mkdir(mode=0o700, exist_ok=True)
            private_config.write_bytes(ssh_payload)
            private_config.chmod(0o600)
            files['/boot/private/ssh-config.bin'] = private_config
        # Include the upstream license whenever the packaged kernel contains lwIP.
        if b'[LWIP] READY DHCP' in args.kernel.read_bytes():
            license_source = Path(__file__).resolve().parents[2] / 'docs/LWIP_LICENSE.txt'
            license_target = stage / 'licenses' / 'LWIP_LICENSE.txt'
            license_target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(license_source, license_target)
            files['/licenses/LWIP_LICENSE.txt'] = license_target
        if 'sshservice.gapp' in names:
            for name in ('DROPBEAR_LICENSE.txt', 'LIBTOMCRYPT_LICENSE.txt'):
                source = Path(__file__).resolve().parents[2] / 'docs' / name
                target = stage / 'licenses' / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, target)
                files['/licenses/' + name] = target
        for app in args.applications:
            target = boot / 'apps' / app.name
            shutil.copyfile(app, target)
            files['/boot/apps/' + app.name] = target
        if args.efi_image:
            # Expose removable-media boot programs in the ISO filesystem too.
            # Rufus ISO extraction mode needs these files outside the FAT image.
            efi_source = args.efi_image.parent / 'efi-files' / 'EFI' / 'BOOT'
            efi_target = stage / 'EFI' / 'BOOT'
            efi_target.mkdir(parents=True)
            for name in ('BOOTX64.EFI', 'BOOTIA32.EFI'):
                source = efi_source / name
                if not source.is_file():
                    raise RuntimeError(f'Missing EFI executable: {source}')
                target = efi_target / name
                shutil.copyfile(source, target)
                files['/EFI/BOOT/' + name] = target
            # Make GRUB command autoloading independent of the embedded image prefix.
            for platform in ('x86_64-efi', 'i386-efi'):
                source = args.efi_image.parent / 'root/usr/lib/grub' / platform
                if not (source / 'normal.mod').is_file():
                    raise RuntimeError(f'Missing EFI GRUB modules: {source}')
                shutil.copytree(source, boot / 'grub' / platform)
        run('grub-script-check', boot / 'grub/grub.cfg')
        image = work / 'graphos.iso'
        if args.efi_image:
            # Preserve GRUB's BIOS boot code and append a real EFI partition.
            # Both EFI firmware architectures share the same FAT image.
            run('grub-mkrescue', '-o', image, stage,
                '-append_partition', '2', '0xef', args.efi_image,
                '-appended_part_as_gpt',
                '-eltorito-alt-boot',
                '-e', '--interval:appended_partition_2:all::',
                '-no-emul-boot')
        else:
            run('grub-mkrescue', '-o', image, stage)
        verify = work / 'verify'
        verify.mkdir()
        command = ['xorriso', '-osirrox', 'on', '-indev', str(image)]
        for index, path in enumerate(files):
            command.extend(['-extract', path, str(verify / str(index))])
        run(*command)
        for index, (path, original) in enumerate(files.items()):
            if (verify / str(index)).read_bytes() != original.read_bytes():
                raise RuntimeError(f'ISO verification failed: {path}')
        try:
            image.replace(output)
        except PermissionError as error:
            # Preserve the verified image when Windows or a hypervisor locks the destination.
            import uuid
            recovery = output.with_name(output.stem + '.pending-' + uuid.uuid4().hex[:12] + '.iso')
            try:
                image.rename(recovery)
            except OSError as recovery_error:
                raise RuntimeError('Cannot replace the destination ISO or preserve the new image: ' + str(recovery_error)) from error
            print('[ERROR] Destination ISO cannot be replaced: ' + str(output), flush=True)
            print('[INFO] The existing ISO has not been modified.', flush=True)
            print('[INFO] Verified new ISO preserved at: ' + str(recovery), flush=True)
            print('[INFO] Check whether VirtualBox, QEMU or another application is using the destination ISO.', flush=True)
            print('[INFO] Release the file lock before rebuilding or replacing the destination.', flush=True)
            raise SystemExit(1)
    print(f'PASS: {output} verified with {len(args.applications)} applications')
    for app in args.applications:
        print('  ' + app.name)


if __name__ == '__main__':
    main()
