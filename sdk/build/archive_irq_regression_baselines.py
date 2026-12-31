"""Preserve earlier MSI and SMP fixture artifacts before rebuilding."""
import hashlib
import json
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / 'build/phase56-baselines/pre-irq-affinity'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    assert not ARCHIVE.exists(), 'Archive already exists; do not overwrite earlier evidence'
    paths = [ROOT / 'build/msi-probe/x86_64/kernel.bin',
             ROOT / 'build/smp-sync/x86_64/kernel.bin']
    for name in ('msi-probe', 'smp-sync'):
        directory = ROOT / 'build/runtime-acceptance' / name
        assert (directory / 'desktop.iso').is_file()
        assert (directory / 'headless.iso').is_file()
        paths.extend(path for path in directory.rglob('*')
                     if path.is_file() and path.suffix.lower() in ('.iso', '.cfg', '.log'))
    before = {path.relative_to(ROOT).as_posix(): digest(path) for path in paths}
    ARCHIVE.mkdir(parents=True, exist_ok=False)
    for relative, expected in before.items():
        source = ROOT / relative
        target = ARCHIVE / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
        assert digest(target) == expected, relative
        assert digest(source) == expected, relative
    manifest = ARCHIVE / 'sha256.json'
    manifest.write_text(json.dumps(before, indent=2, sort_keys=True), encoding='utf-8')
    print('PASS: Preserved earlier MSI/SMP kernels, images, configurations and logs:', len(before), flush=True)
    print(manifest, flush=True)


if __name__ == '__main__':
    main()
