"""Isolated release-gate regression tests; never approve a real SDK candidate."""
import datetime
import json
import hashlib
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import release_gate as gate
import release_content as content
import publish_sdk as publisher


class ReleaseGateTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix='yuanxiangos-release-test-')
        self.addCleanup(self.directory.cleanup)
        self.base = Path(self.directory.name)
        self.root = self.base / 'synthetic-candidate'
        self.root.mkdir()
        (self.root / 'licenses').mkdir()
        self.metadata = {'version': 'TEST-ONLY', 'distributionStatus': 'development-only', 'redistributionApproved': False}
        self.write_json(self.root / 'sdk.json', self.metadata)
        (self.root / 'licenses/NOTICE.txt').write_text('Synthetic test fixture', encoding='utf-8')
        self.manifest()
        self.review_path = self.base / 'test-review.json'
        self.review = gate.read_json(gate.HERE / 'licensing/release-review.template.json')
        self.review.update({'candidateManifestSha256': gate.digest(self.root / gate.MANIFEST), 'sdkVersion': 'TEST-ONLY', 'reviewer': 'SYNTHETIC UNIT TEST - NOT AUTHORIZATION', 'reviewedAtUtc': datetime.datetime.now(datetime.timezone.utc).isoformat(), 'approved': True, 'unresolvedIssues': []})
        self.review['checks'] = {name: True for name in self.review['checks']}
        self.review['evidence'] = {name: 'Synthetic unit test evidence only' for name in self.review['evidence']}
        self.save_review()

    def write_json(self, path, value):
        path.write_text(json.dumps(value, indent=2), encoding='utf-8')

    def manifest(self):
        files = {p.relative_to(self.root).as_posix(): gate.digest(p) for p in self.root.rglob('*') if p.is_file() and p.name != gate.MANIFEST}
        self.write_json(self.root / gate.MANIFEST, files)

    def save_review(self):
        self.write_json(self.review_path, self.review)

    def verify_review(self):
        return gate.verify_review(self.root, self.metadata, self.review_path)

    def test_valid_synthetic_review(self):
        self.assertTrue(self.verify_review()['approved'])

    def test_unapproved_review(self):
        self.review['approved'] = False
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_incomplete_check(self):
        self.review['checks']['firstPartyOwnershipAndLicenseAuthority'] = False
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_missing_check(self):
        self.review['checks'].pop('freeSdkTermsApproved')
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_stale_manifest_approval(self):
        (self.root / 'licenses/NOTICE.txt').write_text('Changed fixture', encoding='utf-8')
        self.manifest()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_tampered_file(self):
        (self.root / 'licenses/NOTICE.txt').write_text('Changed fixture', encoding='utf-8')
        with self.assertRaises(ValueError):
            gate.verify_inventory(self.root)

    def test_untracked_file(self):
        (self.root / 'unexpected.txt').write_text('unexpected', encoding='utf-8')
        with self.assertRaises(ValueError):
            gate.verify_inventory(self.root)

    def test_review_version_mismatch(self):
        self.review['sdkVersion'] = 'wrong'
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_unresolved_issue(self):
        self.review['unresolvedIssues'] = ['Missing component approval']
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_empty_evidence(self):
        self.review['evidence']['thirdPartyLicensing'] = ''
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_missing_reviewer(self):
        self.review['reviewer'] = ''
        self.save_review()
        with self.assertRaises(ValueError):
            self.verify_review()

    def test_unsafe_manifest_paths(self):
        for name in ('../private.txt', '/absolute.txt', 'C:/secret.txt', 'a\\b.txt', 'a//b'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                gate.safe_name(name)

    def test_forbidden_sensitive_files(self):
        for name in ('tools/cmake/share/Templates/Windows/Windows_TemporaryKey.pfx', 'docs/.env', 'ssh/id_ed25519', 'system/private.iso', 'bin/debug.pdb', '.git/config', 'apps/Example.xap', 'apps/Example.XAP', 'apps/Legacy.gapp', 'apps/Legacy.GAPP'):
            self.assertTrue(content.forbidden(name), name)

    def test_publisher_rejects_unapproved_fixture(self):
        self.review['approved'] = False
        self.save_review()
        output = self.base / 'must-not-exist.zip'
        report = {'candidateManifestSha256': gate.digest(self.root / gate.MANIFEST)}
        with patch.object(publisher, 'inspect_candidate', return_value=report), self.assertRaises(ValueError):
            publisher.create_public_archive(self.root, self.review_path, output)
        self.assertFalse(output.exists())
        self.assertFalse(output.with_suffix('.zip.sha256').exists())

    def test_publisher_synthetic_positive_branch(self):
        # Only the full-size component/content inspection is mocked. Review,
        # hashing, archive creation and the original candidate preservation are real.
        gate.verify_inventory(self.root)
        output = self.base / 'synthetic-public-test.zip'
        original = (self.root / 'sdk.json').read_bytes()
        report = {'candidateManifestSha256': gate.digest(self.root / gate.MANIFEST)}
        with patch.object(publisher, 'inspect_candidate', return_value=report):
            result = publisher.create_public_archive(self.root, self.review_path, output)
        self.assertEqual(result['sha256'], gate.digest(output))
        self.assertEqual((self.root / 'sdk.json').read_bytes(), original)
        self.assertTrue(output.with_suffix('.zip.sha256').is_file())
        with zipfile.ZipFile(output) as archive:
            metadata = json.loads(archive.read(self.root.name + '/sdk.json'))
            self.assertIs(metadata['redistributionApproved'], True)
            self.assertEqual(metadata['distributionStatus'], 'public-release')
            self.assertEqual(metadata['approvedCandidateManifestSha256'], report['candidateManifestSha256'])
            self.assertFalse(any('test-review.json' in name for name in archive.namelist()))


if __name__ == '__main__':
    unittest.main(verbosity=2)
