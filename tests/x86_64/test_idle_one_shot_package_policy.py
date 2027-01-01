"""Verify runtime idle one-shot build and package isolation."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/idle-one-shot'
NORMAL = ROOT / 'build/x86_64/kernel.bin'
FIXTURE = ROOT / 'build/idle-one-shot-fixture/x86_64/kernel.bin'
CONFIG = WORK / 'desktop.cfg'
TARGET = WORK / 'desktop.iso'
MARKER = b'IDLE-ONE-SHOT-FIXTURE'
REQUIRED = ('yuanxiangos.idle_one_shot=1', 'yuanxiangos.irq=apic',
            'yuanxiangos.clocksource=hpet', 'yuanxiangos.clockevent=calibrate',
            'yuanxiangos.runtime_probe=1')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def reject(command, expected, name):
    result = subprocess.run(command, cwd=ROOT, capture_output=True,
                            text=True, timeout=30)
    diagnostic = result.stdout + result.stderr
    assert result.returncode != 0, ('Unexpected authorization', name)
    assert expected in diagnostic, (name, expected, diagnostic)
    print('[PASS]', name, flush=True)


def main():
    protected = [NORMAL, FIXTURE, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso']
    protected.extend(sorted((ROOT / 'build/runtime-acceptance').rglob('*.iso')))
    protected.extend(sorted((ROOT / 'build/applications/x86_64').glob('*.xap')))
    before = {path: digest(path) for path in protected}
    assert MARKER not in NORMAL.read_bytes()
    assert MARKER in FIXTURE.read_bytes()
    passed = 0
    try:
        build = ['make', '-f', 'Makefile.x86_64', '-n', 'IDLE_ONE_SHOT_FIXTURE=1']
        for output in ('build/x86_64', 'build/phase56-one-shot/x86_64'):
            reject(build + ['OUT=' + output, 'all'], 'IDLE_ONE_SHOT_FIXTURE requires OUT=', 'Wrong output: ' + output)
            passed += 1
        conflicts = ('SMP_FIXTURE', 'AP_STARTUP_FIXTURE', 'AP_MULTI_FIXTURE',
                     'STORAGE_WAIT_FIXTURE', 'BLOCK_WRITE_FIXTURE',
                     'CLOCK_EVENT_FAULT_FIXTURE', 'WATCHDOG_FAULT_FIXTURE',
                     'PCI_CHANGE_FIXTURE', 'VIRTIO_RESET_FAULT_FIXTURE',
                     'ACPI_QEMU_FIXTURE', 'VIRTIO_LIFECYCLE_FIXTURE',
                     'VIRTIO_LIFECYCLE_FAULT_FIXTURE', 'VIRTIO_NET_IRQ_LOSS_FIXTURE',
                     'MSI_PROBE_FIXTURE')
        for conflict in conflicts:
            reject(build + ['OUT=build/idle-one-shot-fixture/x86_64', conflict + '=1', 'all'],
                   'IDLE_ONE_SHOT_FIXTURE forbids conflicting', 'Build conflict: ' + conflict)
            passed += 1
        reject(build + ['OUT=build/idle-one-shot-fixture/x86_64', 'CLOCK_SOURCE_FAULT_FIXTURE=1', 'all'],
               'CLOCK_SOURCE_FAULT_FIXTURE requires OUT=', 'Clock source fault conflict')
        passed += 1
        for fault in ('loss', 'claimed', 'unclaimed'):
            reject(build + ['OUT=build/idle-one-shot-fixture/x86_64', 'NETIRQ_FAULT_FIXTURE=' + fault, 'all'],
                   'IDLE_ONE_SHOT_FIXTURE forbids conflicting', 'Network IRQ fault: ' + fault)
            passed += 1
        with tempfile.TemporaryDirectory(prefix='idle-policy-', dir=WORK) as folder:
            temporary = Path(folder)
            copied = temporary / 'kernel.bin'
            copied.write_bytes(FIXTURE.read_bytes())
            wrong_output = temporary / 'desktop.iso'
            flag = ['--allow-idle-one-shot']
            mismatch = 'matching explicit authorization'
            isolated = 'Invalid isolated runtime idle one-shot'
            invalid = 'Invalid or conflicting runtime idle one-shot boot authorization'
            cases = [
                ('Missing package flag', FIXTURE, CONFIG, TARGET, [], mismatch),
                ('Wrong kernel', NORMAL, CONFIG, TARGET, flag, mismatch),
                ('Copied kernel', copied, CONFIG, TARGET, flag, isolated),
                ('Wrong output directory', FIXTURE, CONFIG, wrong_output, flag, isolated),
                ('Wrong output filename', FIXTURE, CONFIG, WORK / 'invalid.iso', flag, isolated),
                ('Production ISO', FIXTURE, CONFIG, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', flag, isolated),
                ('Conflicting storage flag', FIXTURE, CONFIG, TARGET, flag + ['--allow-storage-wait'], isolated),
                ('Conflicting watchdog flag', FIXTURE, CONFIG, TARGET, flag + ['--allow-watchdog-fault'], isolated),
                ('Conflicting SMP flag', FIXTURE, CONFIG, TARGET, flag + ['--allow-smp-sync'], isolated),
                ('Normal image boot token', NORMAL, CONFIG, TARGET, [], 'authorization is forbidden in normal images'),
            ]
            source = CONFIG.read_text(encoding='utf-8')
            mutations = []
            for token in REQUIRED:
                assert source.count(token) == 2, token
                mutations.extend((
                    ('Missing ' + token, source.replace(token, '')),
                    ('Partial ' + token, source.replace(token, '', 1)),
                    ('Duplicate ' + token, source.replace(token, token + ' ' + token, 1)),
                    ('Malformed ' + token, source.replace(token, token + '-invalid', 1)),
                    ('Conflicting ' + token, source.replace(token, token + ' ' + token.split('=')[0] + '=0', 1)),
                ))
            for token in ('yuanxiangos.block_write=1', 'yuanxiangos.ap_startup=1',
                          'yuanxiangos.smp_acceptance=1', 'yuanxiangos.clockfault=stall',
                          'yuanxiangos.watchdogfault=stall', 'yuanxiangos.pcifault=1',
                          'yuanxiangos.storage_removal=1', 'yuanxiangos.persistent_probe=1',
                          'yuanxiangos.netirq=msix', 'yuanxiangos.netstopfault=1'):
                mutations.append(('Conflicting boot token ' + token,
                                  source.replace(REQUIRED[0], REQUIRED[0] + ' ' + token, 1)))
            for index, (name, text) in enumerate(mutations):
                changed = temporary / ('case-%d.cfg' % index)
                changed.write_text(text, encoding='utf-8')
                cases.append((name, FIXTURE, changed, TARGET, flag, invalid))
            for name, kernel, grub, target, flags, expected in cases:
                reject([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64',
                        '--kernel', str(kernel), '--grub', str(grub), '--output', str(target),
                        *flags], expected, name)
                passed += 1
                assert not wrong_output.exists()
                assert not (WORK / 'invalid.iso').exists()
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, ('Protected artifact changed', path)
        print('[PASS] Protected artifacts unchanged:', len(before), flush=True)
    assert passed == 65, passed
    print('[PASS] Idle one-shot build/package isolation 65/65', flush=True)


if __name__ == '__main__':
    main()
