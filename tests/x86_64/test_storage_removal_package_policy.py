"""Verify dedicated storage-removal image authorization and isolation."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/pci-change'
FIXTURE = ROOT / 'build/pci-change/x86_64/kernel.bin'
NORMAL = ROOT / 'build/x86_64/kernel.bin'
TOKEN = 'yuanxiangos.storage_removal=1'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    protected = [WORK / (mode + suffix) for mode in ('desktop', 'headless')
                 for suffix in ('-storage.iso', '.iso')]
    baseline = {path: digest(path) for path in protected if path.is_file()}
    assert WORK / 'desktop-storage.iso' in baseline
    assert WORK / 'headless-storage.iso' in baseline
    original = (WORK / 'desktop-storage.cfg').read_text(encoding='utf-8')
    assert original.count(TOKEN) == 2
    assert b'[PCI-CHANGE-FIXTURE]' not in NORMAL.read_bytes()
    passed = 0
    with tempfile.TemporaryDirectory(prefix='storage-policy-', dir=WORK) as name:
        temporary = Path(name)
        target = WORK / 'desktop-storage.iso'
        variants = {
            'missing': original.replace(TOKEN, ''),
            'partial': original.replace(TOKEN, '', 1),
            'duplicate': original.replace(TOKEN, TOKEN + ' ' + TOKEN, 1),
            'invalid': original.replace(TOKEN, 'yuanxiangos.storage_removal=invalid'),
            'conflicting': original.replace(TOKEN, TOKEN + ' yuanxiangos.storage_removal=0', 1),
            'runtime missing': original.replace('yuanxiangos.runtime_probe=1', '', 1),
            'block probe conflict': original.replace(TOKEN, TOKEN + ' yuanxiangos.block_probe=1', 1),
            'PCI fault conflict': original.replace(TOKEN, TOKEN + ' yuanxiangos.pcifault=reset', 1),
            'block write conflict': original.replace(TOKEN, TOKEN + ' yuanxiangos.block_write=fixture', 1),
        }
        cases = []
        for index, (label, text) in enumerate(variants.items()):
            cfg = temporary / (str(index) + '.cfg')
            cfg.write_text(text, encoding='utf-8')
            cases.append((label, FIXTURE, cfg, target, ['--allow-pci-change'],
                          'explicit isolated authorization'))
        valid = WORK / 'desktop-storage.cfg'
        cases.extend([
            ('normal PCI image with storage authorization', FIXTURE, valid, WORK / 'desktop.iso',
             ['--allow-pci-change'], 'requires a dedicated storage removal image'),
            ('missing PCI authorization', FIXTURE, valid, target, [], 'without explicit acceptance authorization'),
            ('production kernel with PCI authorization', NORMAL, valid, target,
             ['--allow-pci-change'], 'Invalid isolated PCI change kernel'),
            ('wrong directory', FIXTURE, valid, temporary / 'desktop-storage.iso',
             ['--allow-pci-change'], 'dedicated runtime acceptance directory'),
            ('wrong filename', FIXTURE, valid, WORK / 'forbidden-storage.iso',
             ['--allow-pci-change'], 'dedicated runtime acceptance directory'),
            ('conflicting block write authorization', FIXTURE, valid, target,
             ['--allow-pci-change', '--allow-block-write'], 'conflicting authorization'),
        ])
        for label, kernel, cfg, output, options, expected in cases:
            existed = output.exists()
            if existed:
                previous = digest(output)
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(kernel), '--grub', str(cfg),
                       '--output', str(output)]
            result = subprocess.run(command + options, cwd=ROOT, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 2, (label, result.returncode, result.stderr)
            assert expected in result.stderr, (label, result.stderr)
            assert output.exists() == existed
            if existed:
                assert digest(output) == previous
            passed += 1
            print('[PASS]', label, flush=True)
    assert all(digest(path) == value for path, value in baseline.items())
    assert passed == len(cases)
    print(f'[PASS] Storage removal packaging isolation {passed}/{len(cases)}', flush=True)


if __name__ == '__main__':
    main()
