"""Fail-closed public SDK release review; never publishes artifacts."""
import argparse
import datetime
import hashlib
import json
import re
from pathlib import Path
from release_content import verify_content

HERE = Path(__file__).resolve().parent
POLICY = 'closed-source-os-free-sdk-open-application-ecosystem'
MANIFEST = 'distribution-files.json'


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    with path.open('rb') as stream:
        result = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
        return result.hexdigest()


def read_json(path):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            require(key not in result, 'Duplicate JSON key: ' + key)
            result[key] = value
        return result
    return json.loads(path.read_text(encoding='utf-8'), object_pairs_hook=unique)


def safe_name(name):
    require(isinstance(name, str) and '\\' not in name and ':' not in name, 'Unsafe manifest path')
    require(all(part not in ('', '.', '..') for part in name.split('/')), 'Unsafe manifest path: ' + name)
    return name


def verify_inventory(root):
    root = root.resolve()
    expected = read_json(root / MANIFEST)
    require(isinstance(expected, dict) and bool(expected), 'Invalid distribution manifest')
    actual = {}
    folded = set()
    for path in root.rglob('*'):
        import stat
        attributes = getattr(path.lstat(), 'st_file_attributes', 0)
        require(not path.is_symlink() and not (attributes & getattr(stat, 'FILE_ATTRIBUTE_REPARSE_POINT', 0x400)), 'Symlink, junction or reparse point forbidden: ' + str(path))
        if not path.is_file():
            require(path.is_dir(), 'Unsupported filesystem entry')
            continue
        name = safe_name(path.relative_to(root).as_posix())
        require(name.casefold() not in folded, 'Case-insensitive path collision: ' + name)
        folded.add(name.casefold())
        if name != MANIFEST:
            actual[name] = path
    require(set(expected) == set(actual), 'Distribution inventory differs from manifest')
    for name, value in expected.items():
        safe_name(name)
        require(isinstance(value, str) and re.fullmatch(r'[0-9a-f]{64}', value), 'Invalid SHA256: ' + name)
        require(digest(actual[name]) == value, 'Distribution hash mismatch: ' + name)
    return expected


def verify_notices(root):
    records = read_json(root / 'licenses/sources.json')
    require(isinstance(records, list) and bool(records), 'Missing notice provenance')
    names = set()
    for record in records:
        name = safe_name(record['file'])
        require(name not in names, 'Duplicate notice: ' + name)
        names.add(name)
        require(isinstance(record['source'], str) and bool(record['source'].strip()), 'Missing notice source: ' + name)
        path = root / 'licenses' / name
        require(path.is_file() and path.stat().st_size > 0, 'Missing notice: ' + name)
        require(digest(path) == record['sha256'], 'Notice hash mismatch: ' + name)
    required = {'LLVM/llvm-LICENSE.TXT', 'LLVM/clang-LICENSE.TXT', 'LLVM/clang-tools-extra-LICENSE.TXT', 'LLVM/lld-LICENSE.TXT', 'LLVM/compiler-rt-LICENSE.TXT', 'CMake/LICENSE.rst', 'Ninja/COPYING', 'dotnet/LICENSE.TXT', 'dotnet/THIRD-PARTY-NOTICES.TXT'}
    require(required <= names, 'Required primary notice files missing')
    return len(names)


def verify_policy(root):
    metadata = read_json(root / 'sdk.json')
    require(metadata.get('distributionStatus') == 'development-only', 'Candidate must be development-only')
    require(metadata.get('redistributionApproved') is False, 'Candidate approval metadata must be false')
    require(metadata.get('licensingPolicy') == POLICY, 'Incorrect product policy')
    require(type(metadata.get('sdkDevelopmentFee')) is int and metadata['sdkDevelopmentFee'] == 0, 'SDK must be free')
    require(metadata.get('applicationRoyaltyRequired') is False, 'Application royalties forbidden')
    require(metadata.get('applicationLicenseChoice') == 'developer-controlled', 'Application licensing must remain developer-controlled')
    require(metadata.get('publicReleaseReviewRequired') is True, 'Release review must remain enabled')
    for name in ('LICENSE-MIT.txt', 'LICENSE-SDK.txt', 'license-map.json'):
        path = root / 'licenses/yuanxiangos' / name
        require(path.is_file() and path.stat().st_size > 0, 'Missing first-party licensing file: ' + name)
        require(digest(path) == digest(HERE / 'licensing' / name), 'First-party licensing file differs from project policy: ' + name)
    return metadata


def verify_review(root, metadata, review_path):
    template = read_json(HERE / 'licensing/release-review.template.json')
    review = read_json(review_path)
    require(review.get('schemaVersion') == 1, 'Unsupported review schema')
    require(review.get('approved') is True, 'Public redistribution not approved')
    require(review.get('candidateManifestSha256') == digest(root / MANIFEST), 'Review does not identify this exact candidate')
    require(review.get('sdkVersion') == metadata['version'], 'Review version mismatch')
    require(isinstance(review.get('reviewer'), str) and bool(review['reviewer'].strip()), 'Authorized reviewer identity required')
    timestamp = datetime.datetime.fromisoformat(review['reviewedAtUtc'].replace('Z', '+00:00'))
    require(timestamp.utcoffset() == datetime.timedelta(0), 'Review timestamp must be UTC')
    require(timestamp <= datetime.datetime.now(datetime.timezone.utc), 'Review timestamp is in the future')
    checks = review.get('checks', {})
    require(set(checks) == set(template['checks']), 'Review checklist mismatch')
    require(all(value is True for value in checks.values()), 'Review has incomplete mandatory checks')
    evidence = review.get('evidence', {})
    require(set(evidence) == set(template['evidence']), 'Review evidence categories mismatch')
    require(all(isinstance(item, str) and item.strip() for item in evidence.values()), 'Review evidence is incomplete')
    require(review.get('unresolvedIssues') == [], 'Unresolved review issues remain')
    return review


def inspect_candidate(root):
    root = root.resolve()
    inventory = verify_inventory(root)
    metadata = verify_policy(root)
    notices = verify_notices(root)
    content = verify_content(root, inventory)
    return {'sdkVersion': metadata['version'], 'candidateManifestSha256': digest(root / MANIFEST), 'fileCount': len(inventory) + 1, 'verifiedNoticeCount': notices, 'licensingPolicy': POLICY, 'contentReview': content, 'publicReleaseApproved': False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--distribution', type=Path, required=True)
    parser.add_argument('--review', type=Path)
    args = parser.parse_args()
    report = inspect_candidate(args.distribution)
    if args.review:
        verify_review(args.distribution, read_json(args.distribution / 'sdk.json'), args.review)
        report['reviewRecordAccepted'] = True
    print(json.dumps(report, indent=2))
    print('[NOTICE] Mechanical review checks only; this is not legal advice, reviewer authentication or publication.')


if __name__ == '__main__':
    main()
