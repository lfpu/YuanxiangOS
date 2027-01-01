"""Verify Storage diagnostic build and packaging isolation."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/storage-wait'
NORMAL = ROOT / 'build/storage-wait/x86_64/kernel.bin'
FIXTURE = ROOT / 'build/storage-wait-fixture/x86_64/kernel.bin'
CONFIG = WORK / 'desktop.cfg'
TARGET = WORK / 'desktop.iso'
MARKER = b'[STORAGE-WAIT-FIXTURE]'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    protected = [NORMAL, FIXTURE, ROOT / 'build/x86_64/kernel.bin',
                 ROOT / 'build/x86_64/yuanxiangos-hybrid.iso']
    protected.extend(sorted((ROOT / 'build/runtime-acceptance').rglob('*.iso')))
    protected.extend(sorted((ROOT / 'build/applications/x86_64').glob('*.xap')))
    protected = list(dict.fromkeys(protected))
    before = {path: digest(path) for path in protected}
    assert MARKER not in NORMAL.read_bytes()
    assert MARKER in FIXTURE.read_bytes()
    passed = 0
    try:
        invalid_builds = [
            ['STORAGE_WAIT_FIXTURE=1'],
            ['STORAGE_WAIT_FIXTURE=1', 'OUT=build/storage-wait/x86_64'],
        ]
        for conflict in ('BLOCK_WRITE_FIXTURE', 'SMP_FIXTURE', 'AP_STARTUP_FIXTURE',
                         'VIRTIO_RESET_FAULT_FIXTURE', 'PCI_CHANGE_FIXTURE'):
            invalid_builds.append(['STORAGE_WAIT_FIXTURE=1',
                                   'OUT=build/storage-wait-fixture/x86_64', conflict + '=1'])
        for options in invalid_builds:
            result = subprocess.run(['make', '-f', 'Makefile.x86_64', '-n', *options, 'all'],
                                    cwd=ROOT, capture_output=True, text=True)
            assert result.returncode != 0, options
            diagnostic = result.stdout + result.stderr
            # An earlier fixture-specific output guard can reject the build
            # before the Storage conflict guard is reached. Both fail closed.
            expected = 'STORAGE_WAIT_FIXTURE'
            if 'VIRTIO_RESET_FAULT_FIXTURE=1' in options:
                expected = 'VIRTIO_RESET_FAULT_FIXTURE requires OUT=build/virtio-reset-fault/x86_64'
            assert expected in diagnostic, (options, expected, diagnostic)
            passed += 1
            print('[PASS] Build rejected:', ' '.join(options), flush=True)
        with tempfile.TemporaryDirectory(prefix='storage-policy-', dir=WORK) as folder:
            temporary = Path(folder)
            copied = temporary / 'kernel.bin'
            copied.write_bytes(FIXTURE.read_bytes())
            wrong_output = temporary / 'desktop.iso'
            flag = ['--allow-storage-wait']
            cases = [
                ('missing authorization', FIXTURE, CONFIG, TARGET, [], 'matching explicit authorization'),
                ('normal kernel', NORMAL, CONFIG, TARGET, flag, 'matching explicit authorization'),
                ('copied fixture', copied, CONFIG, TARGET, flag, 'Invalid isolated Storage wait'),
                ('wrong output directory', FIXTURE, CONFIG, wrong_output, flag, 'Invalid isolated Storage wait'),
                ('wrong output filename', FIXTURE, CONFIG, WORK / 'invalid.iso', flag, 'Invalid isolated Storage wait'),
                ('production output', FIXTURE, CONFIG, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', flag, 'Invalid isolated Storage wait'),
                ('conflicting block write', FIXTURE, CONFIG, TARGET, flag + ['--allow-block-write'], 'Invalid isolated Storage wait'),
                ('conflicting watchdog', FIXTURE, CONFIG, TARGET, flag + ['--allow-watchdog-fault'], 'Invalid isolated Storage wait'),
                ('wrong architecture', FIXTURE, CONFIG, TARGET, flag + ['--arch', 'i386'], 'Invalid isolated Storage wait'),
            ]
            source = CONFIG.read_text(encoding='utf-8')
            block = 'yuanxiangos.block_probe=1'
            runtime = 'yuanxiangos.runtime_probe=1'
            assert source.count(block) == source.count(runtime) == 2
            mutations = [
                ('missing block authorization', source.replace(block, '')),
                ('partial block authorization', source.replace(block, '', 1)),
                ('duplicate block authorization', source.replace(block, block + ' ' + block, 1)),
                ('disabled block authorization', source.replace(block, 'yuanxiangos.block_probe=0')),
                ('malformed block authorization', source.replace(block, block + '-invalid')),
                ('conflicting block authorization', source.replace(block, block + ' yuanxiangos.block_probe=0', 1)),
                ('missing runtime authorization', source.replace(runtime, '')),
                ('partial runtime authorization', source.replace(runtime, '', 1)),
                ('duplicate runtime authorization', source.replace(runtime, runtime + ' ' + runtime, 1)),
                ('conflicting boot write', source.replace(block, block + ' yuanxiangos.block_write=1', 1)),
                ('conflicting SMP boot', source.replace(block, block + ' yuanxiangos.smp_acceptance=1', 1)),
                ('conflicting watchdog boot', source.replace(block, block + ' yuanxiangos.watchdogfault=stall', 1)),
            ]
            for index, (name, text) in enumerate(mutations):
                changed = temporary / ('case-%d.cfg' % index)
                changed.write_text(text, encoding='utf-8')
                cases.append((name, FIXTURE, changed, TARGET, flag, 'Invalid Storage wait boot authorization'))
            for name, kernel, grub, target, flags, expected in cases:
                result = subprocess.run([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64',
                                         '--kernel', str(kernel), '--grub', str(grub),
                                         '--output', str(target), *flags], cwd=ROOT,
                                        capture_output=True, text=True)
                diagnostic = result.stdout + result.stderr
                assert result.returncode != 0, ('Unexpected authorization', name)
                assert expected in diagnostic, (name, expected, diagnostic)
                assert not wrong_output.exists()
                assert not (WORK / 'invalid.iso').exists()
                passed += 1
                print('[PASS] Package rejected:', name, flush=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, ('Protected artifact changed', path)
        print('[PASS] Protected artifacts unchanged:', len(before))
    assert passed == 28, passed
    print('[PASS] Storage wait build/package isolation 28/28')


if __name__ == '__main__':
    main()
