"""Package GraphOS applications into a GRUB ISO without rebuilding the kernel.
Run under Linux/WSL with grub-mkrescue, grub-script-check and xorriso installed.
"""
import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


def run(*args):
    subprocess.run([str(a) for a in args], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', required=True, type=Path)
    parser.add_argument('--grub', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('applications', nargs='*', type=Path)
    args = parser.parse_args()
    if not args.kernel.is_file() or not args.kernel.stat().st_size:
        parser.error('Missing kernel image')
    if len(args.applications) > 16:
        parser.error('At most 16 boot applications are supported')
    names = set()
    for app in args.applications:
        if not re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9_.-]{0,25}\.gapp', app.name):
            parser.error(f'Invalid application filename: {app.name}')
        if app.name.lower() in names:
            parser.error(f'Duplicate application: {app.name}')
        names.add(app.name.lower())
        if not app.is_file() or not 0 < app.stat().st_size <= 4 * 1024 * 1024:
            parser.error(f'Invalid application size or missing file: {app}')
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
            f'                    if ! module /boot/apps/{app.name} {app.name}; then',
            '                        set app_load_failed=1',
            f"                        echo 'ERROR: Failed to load {app.name}'",
            '                    fi',
        ])
    lines.extend(['                    if [ "$app_load_failed" = 0 ]; then',
                  '                        boot', '                    fi', '                    '])
    config = config[:start] + '\n'.join(lines) + config[stop:]
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    run('grub-file', '--is-x86-multiboot', args.kernel)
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
        for app in args.applications:
            target = boot / 'apps' / app.name
            shutil.copyfile(app, target)
            files['/boot/apps/' + app.name] = target
        run('grub-script-check', boot / 'grub/grub.cfg')
        image = work / 'graphos.iso'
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
        image.replace(output)
    print(f'PASS: {output} verified with {len(args.applications)} applications')
    for app in args.applications:
        print('  ' + app.name)


if __name__ == '__main__':
    main()
