"""Export the canonical public YuanxiangOS ABI without copying kernel sources."""
import argparse
import hashlib
import json
import re
import shutil
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def export(destination):
    destination = destination.resolve()
    if destination.exists():
        raise ValueError('Export destination already exists: ' + str(destination))
    source = ROOT / 'sdk/include/yuanxiangos'
    names = [line.strip() for line in (HERE / 'public-headers.txt').read_text(encoding='utf-8').splitlines() if line.strip() and not line.startswith('#')]
    if len(names) != len(set(names)):
        raise ValueError('Duplicate public header')
    for name in names:
        if not re.fullmatch(r'[a-z0-9_]+\.h', name):
            raise ValueError('Invalid public header name: ' + name)
        text = (source / name).read_text(encoding='utf-8')
        for dependency in re.findall(r'^\s*#\s*include\s*"([^"]+)"', text, re.M):
            if dependency not in names:
                raise ValueError(f'Public header dependency missing: {name} -> {dependency}')
    destination.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix='.yuanxiangos-sdk-', dir=destination.parent))
    try:
        headers = stage / 'sysroot/include/yuanxiangos'
        headers.mkdir(parents=True)
        for name in names:
            shutil.copyfile(source / name, headers / name)
        (stage / 'linker').mkdir()
        shutil.copyfile(ROOT / 'sdk/linker/user_x86_64.ld', stage / 'linker/user_x86_64.ld')
        shutil.copyfile(HERE / 'sdk.json', stage / 'sdk.json')
        shutil.copytree(HERE / 'cmake', stage / 'cmake')
        shutil.copytree(HERE / 'templates', stage / 'templates')
        shutil.copytree(HERE / 'runtime', stage / 'runtime')
        (stage / 'docs').mkdir()
        shutil.copyfile(ROOT / 'docs/DEVELOPER_SDK_1_0.md', stage / 'docs/DEVELOPER_SDK_1_0.md')
        shutil.copyfile(HERE / 'QUICK_START.md', stage / 'docs/QUICK_START.md')
        shutil.copyfile(HERE / 'COMPONENTS.md', stage / 'docs/COMPONENTS.md')
        shutil.copyfile(HERE / 'ACCEPTANCE.md', stage / 'docs/ACCEPTANCE.md')
        shutil.copyfile(ROOT / 'docs/LICENSING_POLICY.md', stage / 'docs/LICENSING_POLICY.md')
        shutil.copyfile(HERE / 'licensing/COMPONENT_REVIEW.md', stage / 'docs/COMPONENT_REVIEW.md')
        (stage / 'licenses/yuanxiangos').mkdir(parents=True)
        for name in ('LICENSE-MIT.txt', 'LICENSE-SDK.txt', 'license-map.json'):
            shutil.copyfile(HERE / 'licensing' / name, stage / 'licenses/yuanxiangos' / name)
        files = {p.relative_to(stage).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(stage.rglob('*')) if p.is_file()}
        (stage / 'api-files.json').write_text(json.dumps(files, indent=2) + '\n', encoding='utf-8')
        stage.rename(destination)
    finally:
        if stage.exists():
            shutil.rmtree(stage)
    print(f'[PASS] Exported {len(names)} public headers to {destination}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    export(args.output)


if __name__ == '__main__':
    main()
