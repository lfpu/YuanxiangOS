"""Verify persistent transaction image authorization and isolation."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/block-write'
FIXTURE = ROOT / 'build/block-write/x86_64/kernel.bin'
NORMAL = ROOT / 'build/x86_64/kernel.bin'
TOKEN = 'yuanxiangos.persistent_probe=initialize'
AUTH = ['--allow-block-write']


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    protected = [WORK / (mode + '-persistent-' + stage + '.iso')
                 for mode in ('desktop', 'headless')
                 for stage in ('initialize', 'update', 'verify')]
    protected += [WORK / (mode + '.iso') for mode in ('desktop', 'headless')]
    baseline = {path: digest(path) for path in protected}
    valid = WORK / 'desktop-persistent-initialize.cfg'
    original = valid.read_text(encoding='utf-8')
    assert original.count(TOKEN) == 2
    assert b'[PERSISTENT-PROBE]' not in NORMAL.read_bytes()
    target = WORK / 'desktop-persistent-initialize.iso'
    passed = 0
    with tempfile.TemporaryDirectory(prefix='persistent-policy-', dir=WORK) as name:
        temporary = Path(name)
        variants = {
            'missing': original.replace(TOKEN, ''),
            'partial': original.replace(TOKEN, '', 1),
            'duplicate': original.replace(TOKEN, TOKEN + ' ' + TOKEN, 1),
            'invalid': original.replace(TOKEN, 'yuanxiangos.persistent_probe=invalid'),
            'wrong stage': original.replace(TOKEN, 'yuanxiangos.persistent_probe=update'),
            'conflicting stage': original.replace(TOKEN, TOKEN + ' yuanxiangos.persistent_probe=verify', 1),
        }
        cases = []
        for index, (label, text) in enumerate(variants.items()):
            cfg = temporary / (str(index) + '.cfg')
            cfg.write_text(text, encoding='utf-8')
            cases.append((label, FIXTURE, cfg, target, AUTH, 'explicit authorization in both boot entries'))
        conflicts = ('yuanxiangos.block_probe=1', 'yuanxiangos.partition_probe=1',
                     'yuanxiangos.fat32_probe=valid', 'yuanxiangos.storage_removal=1',
                     'yuanxiangos.pcifault=reset', 'yuanxiangos.watchdogfault=stall')
        for index, option in enumerate(conflicts):
            cfg = temporary / ('conflict-' + str(index) + '.cfg')
            cfg.write_text(original.replace(TOKEN, TOKEN + ' ' + option, 1), encoding='utf-8')
            expected = ('Watchdog fault boot authorization is forbidden in normal images'
                        if option == 'yuanxiangos.watchdogfault=stall' else 'conflicting persistent transaction authorization')
            cases.append((option, FIXTURE, cfg, target, AUTH, expected))
        missing_runtime = temporary / 'missing-runtime.cfg'
        missing_runtime.write_text(original.replace('yuanxiangos.runtime_probe=1', '', 1), encoding='utf-8')
        cases.append(('missing runtime authorization', FIXTURE, missing_runtime, target, AUTH,
                      'conflicting persistent transaction authorization'))
        cases.extend([
            ('normal kernel with persistent boot authorization', NORMAL, valid,
             temporary / 'normal.iso', [], 'forbidden in normal images'),
            ('normal kernel with fixture authorization', NORMAL, valid, target, AUTH,
             'Invalid isolated block write kernel'),
            ('missing fixture authorization', FIXTURE, valid, target, [],
             'without explicit acceptance authorization'),
            ('wrong output directory', FIXTURE, valid, temporary / target.name, AUTH,
             'dedicated acceptance directory'),
            ('wrong output filename', FIXTURE, valid, WORK / 'forbidden-persistent.iso', AUTH,
             'dedicated acceptance directory'),
            ('persistent authorization in raw block fixture', FIXTURE, valid,
             WORK / 'desktop.iso', AUTH, 'forbidden outside dedicated acceptance images'),
            ('conflicting PCI authorization', FIXTURE, valid, target,
             AUTH + ['--allow-pci-change'], 'conflicting authorization'),
        ])
        for label, kernel, cfg, output, options, expected in cases:
            existed = output.exists()
            previous = digest(output) if existed else None
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(kernel),
                       '--grub', str(cfg), '--output', str(output)]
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
    print(f'[PASS] Persistent transaction packaging isolation {passed}/{len(cases)}', flush=True)


if __name__ == '__main__':
    main()
