"""Create an approved public SDK archive locally; never uploads or publishes it."""
import argparse
import hashlib
import json
import tempfile
import zipfile
from pathlib import Path
from release_gate import inspect_candidate, verify_review, read_json, digest, require, MANIFEST


def create_public_archive(root, review_path, output):
    root = root.resolve()
    output = output.resolve()
    checksum = output.with_suffix(output.suffix + '.sha256')
    require(output.suffix.lower() == '.zip', 'Output must be a ZIP archive')
    require(not output.is_relative_to(root), 'Output must be outside candidate directory')
    require(not output.exists() and not checksum.exists(), 'Public output already exists')
    report = inspect_candidate(root)
    metadata = read_json(root / 'sdk.json')
    review = verify_review(root, metadata, review_path)
    manifest_bytes = (root / MANIFEST).read_bytes()
    require(hashlib.sha256(manifest_bytes).hexdigest() == report['candidateManifestSha256'], 'Candidate manifest changed during review')
    require(review['candidateManifestSha256'] == report['candidateManifestSha256'], 'Approval digest mismatch')
    original = json.loads(manifest_bytes)
    approved_metadata = dict(metadata)
    approved_metadata['distributionStatus'] = 'public-release'
    approved_metadata['redistributionApproved'] = True
    approved_metadata['approvedCandidateManifestSha256'] = report['candidateManifestSha256']
    metadata_bytes = (json.dumps(approved_metadata, indent=2) + '\n').encode('utf-8')
    notice_bytes = b'YuanxiangOS Developer SDK: free development, no application royalties, developer-controlled application licensing. See licenses/yuanxiangos for first-party terms. Third-party components retain their respective licenses. Public release review applies to the identified candidate manifest.\n'
    replacements = {'sdk.json': metadata_bytes, 'licenses/NOTICE.txt': notice_bytes}
    require(set(replacements) <= set(original), 'Required release metadata missing')
    expected = dict(original)
    for name, content in replacements.items():
        expected[name] = hashlib.sha256(content).hexdigest()
    final_manifest = (json.dumps(expected, indent=2, sort_keys=True) + '\n').encode('utf-8')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.public-sdk-', dir=output.parent) as tmp:
        temporary = Path(tmp) / output.name
        prefix = root.name + '/'
        with zipfile.ZipFile(temporary, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=3, allowZip64=True) as archive:
            for name in sorted(original):
                require(digest(root / name) == original[name], 'Candidate changed after approval: ' + name)
                if name in replacements:
                    archive.writestr(prefix + name, replacements[name])
                else:
                    archive.write(root / name, prefix + name)
            archive.writestr(prefix + MANIFEST, final_manifest)
        with zipfile.ZipFile(temporary) as archive:
            require(set(archive.namelist()) == {prefix + name for name in expected} | {prefix + MANIFEST}, 'Public ZIP inventory mismatch')
            require(len(archive.namelist()) == len(expected) + 1, 'Duplicate public ZIP entry')
            for name, value in expected.items():
                result = hashlib.sha256()
                with archive.open(prefix + name) as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b''):
                        result.update(block)
                require(result.hexdigest() == value, 'Public ZIP hash mismatch: ' + name)
            require(archive.read(prefix + MANIFEST) == final_manifest, 'Public ZIP manifest mismatch')
        require(digest(root / MANIFEST) == report['candidateManifestSha256'], 'Candidate manifest changed during packaging')
        archive_hash = digest(temporary)
        require(not output.exists() and not checksum.exists(), 'Output appeared during packaging')
        temporary.rename(output)
        try:
            with checksum.open('x', encoding='ascii') as stream:
                stream.write(archive_hash + '  ' + output.name + '\n')
        except Exception:
            output.unlink()
            raise
    return {'archive': str(output), 'sha256': archive_hash, 'approvedCandidateManifestSha256': report['candidateManifestSha256'], 'distributionStatus': 'public-release'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--distribution', type=Path, required=True)
    parser.add_argument('--review', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    result = create_public_archive(args.distribution, args.review, args.output)
    print(json.dumps(result, indent=2))
    print('[PASS] Public SDK archive created locally. Nothing uploaded or published.')


if __name__ == '__main__':
    main()
