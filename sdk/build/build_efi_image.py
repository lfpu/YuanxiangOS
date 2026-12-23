"""Build a project-local dual-architecture EFI boot image without root privileges."""
import argparse
import os
import shutil
import subprocess
from pathlib import Path


def run(*args):
    subprocess.run([str(a) for a in args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--toolchain', type=Path, default=Path('build/toolchain/root'))
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    root = args.toolchain.resolve()
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    boot = output.parent / 'efi-files' / 'EFI' / 'BOOT'
    boot.mkdir(parents=True, exist_ok=True)
    platforms = [('x86_64-efi', 'BOOTX64.EFI'), ('i386-efi', 'BOOTIA32.EFI')]
    modules = 'part_gpt part_msdos fat iso9660 search search_fs_file configfile normal multiboot2 efi_gop all_video gfxterm font echo sleep video video_fb bitmap bitmap_scale gfxmenu terminal test loadenv search_label search_fs_uuid'
    for platform, filename in platforms:
        directory = root / 'usr/lib/grub' / platform
        if not (directory / 'multiboot2.mod').is_file():
            parser.error(f'Missing GRUB platform: {directory}')
        run('grub-mkstandalone', '-O', platform, '-d', directory,
            '--locales=', '--themes=', '--modules=' + modules,
            '-o', boot / filename,
            'boot/grub/grub.cfg=bootloader/efi-bootstrap.cfg')
    tools = root / 'usr/bin'
    for tool in ('mformat', 'mmd', 'mcopy', 'mdir'):
        if not (tools / tool).is_file():
            parser.error(f'Missing local FAT tool: {tool}')
    temporary = output.with_suffix('.tmp')
    with temporary.open('wb') as image:
        image.truncate(32 * 1024 * 1024)
    try:
        run(tools / 'mformat', '-i', temporary, '-T', '65536', '-h', '64', '-s', '32', '-v', 'GRAPHOS_EFI', '::')
        run(tools / 'mmd', '-i', temporary, '::/EFI', '::/EFI/BOOT')
        for _, filename in platforms:
            run(tools / 'mcopy', '-i', temporary, boot / filename, '::/EFI/BOOT/' + filename)
        run(tools / 'mdir', '-i', temporary, '::/EFI/BOOT')
        temporary.replace(output)
    finally:
        if temporary.exists():
            temporary.unlink()
    print(f'PASS: EFI image generated: {output}')


if __name__ == '__main__':
    main()
