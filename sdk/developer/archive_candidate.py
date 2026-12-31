"""Archive an inspected development candidate without changing its approved-review digest."""
import argparse
import hashlib
import json
import tempfile
import zipfile
from pathlib import Path
from release_gate import inspect_candidate, digest, require, MANIFEST


def archive_candidate(root, output):
    root = root.resolve()
    output = output.resolve()
    checksum = output.with_suffix(output.suffix + '.sha256')
    require(output.suffix.lower() == '.zip', 'Expected ZIP output')
    require(not output.is_relative_to(root), 'Output must be outside candidate')
    require(not output.exists() and not checksum.exists(), 'Output already exists')
    report = inspect_candidate(root)
    manifest_bytes = (root / MANIFEST).read_bytes()
    require(hashlib.sha256(manifest_bytes).hexdigest() == report['candidateManifestSha256'], 'Candidate manifest changed')
    expected = json.loads(manifest_bytes)
    prefix = root.name + '/'
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.candidate-archive-', dir=output.parent) as tmp:
        temporary = Path(tmp) / output.name
        with zipfile.ZipFile(temporary, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=3, allowZip64=True) as archive:
            for name in sorted(expected):
                archive.write(root / name, prefix + name)
            archive.writestr(prefix + MANIFEST, manifest_bytes)
        with zipfile.ZipFile(temporary) as archive:
            require(set(archive.namelist()) == {prefix + name for name in expected} | {prefix + MANIFEST}, 'ZIP inventory mismatch')
            require(len(archive.namelist()) == len(expected) + 1, 'Duplicate ZIP entries')
            for name, value in expected.items():
                result = hashlib.sha256()
                with archive.open(prefix + name) as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b''):
                        result.update(block)
                require(result.hexdigest() == value, 'ZIP hash mismatch: ' + name)
            require(archive.read(prefix + MANIFEST) == manifest_bytes, 'ZIP manifest mismatch')
        require(digest(root / MANIFEST) == report['candidateManifestSha256'], 'Candidate manifest changed during archiving')
        archive_sha256 = digest(temporary)
        require(not output.exists() and not checksum.exists(), 'Output appeared during archiving')
        temporary.rename(output)
        try:
            with checksum.open('x', encoding='ascii') as stream:
                stream.write(archive_sha256 + '  ' + output.name + '\n')
        except Exception:
            output.unlink()
            raise
    report.update({'archive': str(output), 'archiveBytes': output.stat().st_size, 'archiveSha256': archive_sha256, 'distributionStatus': 'development-only'})
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--distribution', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(archive_candidate(args.distribution, args.output), indent=2))
    print('[PASS] Verified development candidate archive. Public approval remains required.')


if __name__ == '__main__':
    main()
