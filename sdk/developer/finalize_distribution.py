"""Synchronize final acceptance documentation and generate a verified local SDK ZIP."""
import argparse
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--distribution', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    root = args.distribution.resolve()
    output = args.output.resolve()
    checksum = output.with_suffix(output.suffix + '.sha256')
    if output.exists() or checksum.exists() or output.is_relative_to(root):
        raise ValueError('Output must be a new file outside the distribution')
    metadata = json.loads((root / 'sdk.json').read_text(encoding='utf-8'))
    if metadata['distributionStatus'] != 'development-only' or metadata['redistributionApproved'] is not False:
        raise ValueError('Expected a local development distribution')
    manifest = root / 'distribution-files.json'
    expected = json.loads(manifest.read_text(encoding='utf-8'))
    actual = {p.relative_to(root).as_posix() for p in root.rglob('*') if p.is_file() and p != manifest}
    if actual != set(expected):
        raise ValueError('Unexpected or missing distribution files')
    for name, value in expected.items():
        if digest(root / name) != value:
            raise ValueError('Existing distribution integrity failure: ' + name)
    shutil.copyfile(HERE / 'ACCEPTANCE.md', root / 'docs/ACCEPTANCE.md')
    # The API export inventory also covers the originally exported documentation.
    api = root / 'api-files.json'
    api_files = json.loads(api.read_text(encoding='utf-8'))
    for name in api_files:
        api_files[name] = digest(root / name)
    api.write_text(json.dumps(api_files, indent=2) + '\n', encoding='utf-8')
    files = {name: digest(root / name) for name in sorted(actual)}
    manifest.write_text(json.dumps(files, indent=2) + '\n', encoding='utf-8')
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix('.zip.partial')
    if temporary.exists():
        raise ValueError('Temporary output already exists')
    try:
        with zipfile.ZipFile(temporary, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=3, allowZip64=True) as archive:
            for name in sorted(actual | {'distribution-files.json'}):
                archive.write(root / name, root.name + '/' + name)
        with zipfile.ZipFile(temporary) as archive:
            for name, value in files.items():
                result = hashlib.sha256()
                with archive.open(root.name + '/' + name) as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b''):
                        result.update(block)
                if result.hexdigest() != value:
                    raise ValueError('Archive content mismatch: ' + name)
            if archive.read(root.name + '/distribution-files.json') != manifest.read_bytes():
                raise ValueError('Archive inventory mismatch')
        temporary.rename(output)
        checksum.write_text(digest(output) + '  ' + output.name + '\n', encoding='ascii')
    finally:
        if temporary.exists():
            temporary.unlink()
    print('[PASS] Verified SDK development ZIP:', output)
    print('Archive bytes:', output.stat().st_size)
    print('SHA256:', digest(output))
    print('[NOTICE] Local development use only; public redistribution review remains open.')


if __name__ == '__main__':
    main()
