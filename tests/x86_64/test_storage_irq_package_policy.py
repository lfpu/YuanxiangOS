"""Verify isolated Storage MSI-X build and packaging authorization."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/storage-irq'
FIXTURE = ROOT / 'build/storage-irq-fixture/x86_64/kernel.bin'
WAIT = ROOT / 'build/storage-wait-fixture/x86_64/kernel.bin'
NORMAL = ROOT / 'build/x86_64/kernel.bin'
CONFIG = WORK / 'desktop.cfg'
TARGET = WORK / 'desktop.iso'
MARKER = b'[STORAGE-IRQ-FIXTURE]'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def reject(command, expected):
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    diagnostic = result.stdout + result.stderr
    assert result.returncode != 0, command
    assert expected in diagnostic, (command, expected, diagnostic)
    print('[PASS] Rejected:', ' '.join(map(str, command[1:])), flush=True)


def main():
    protected = [FIXTURE, WAIT, NORMAL, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso']
    protected += list((ROOT / 'build/runtime-acceptance').rglob('*.iso'))
    protected += list((ROOT / 'build/applications/x86_64').glob('*.xap'))
    before = {path: digest(path) for path in protected}
    assert MARKER in FIXTURE.read_bytes()
    assert MARKER not in WAIT.read_bytes()
    assert MARKER not in NORMAL.read_bytes()
    passed = 0
    try:
        for options in ([], ['OUT=build/storage-wait-fixture/x86_64'], ['OUT=build/storage-wait/x86_64']):
            reject(['make', '-f', 'Makefile.x86_64', '-n', 'STORAGE_IRQ_FIXTURE=1', *options, 'all'], 'STORAGE_IRQ_FIXTURE requires OUT=')
            passed += 1
        for conflict in ('STORAGE_WAIT_FIXTURE=1', 'BLOCK_WRITE_FIXTURE=1', 'SMP_FIXTURE=1', 'AP_STARTUP_FIXTURE=1', 'IDLE_ONE_SHOT_FIXTURE=1', 'NETIRQ_FAULT_FIXTURE=loss'):
            reject(['make', '-f', 'Makefile.x86_64', '-n', 'STORAGE_IRQ_FIXTURE=1', 'OUT=build/storage-irq-fixture/x86_64', conflict, 'all'], 'FIXTURE')
            passed += 1
        with tempfile.TemporaryDirectory(prefix='storage-irq-policy-', dir=WORK) as folder:
            temp = Path(folder)
            copied = temp / 'kernel.bin'
            copied.write_bytes(FIXTURE.read_bytes())
            flag = ['--allow-storage-wait']
            cases = [
                (FIXTURE, CONFIG, TARGET, [], 'matching explicit authorization'),
                (NORMAL, CONFIG, TARGET, flag, 'matching explicit authorization'),
                (WAIT, CONFIG, TARGET, flag, 'Invalid isolated Storage wait'),
                (copied, CONFIG, TARGET, flag, 'Invalid isolated Storage wait'),
                (FIXTURE, CONFIG, WORK.parent / 'storage-wait/desktop.iso', flag, 'Invalid isolated Storage wait'),
                (FIXTURE, CONFIG, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', flag, 'Invalid isolated Storage wait'),
                (FIXTURE, CONFIG, temp / 'desktop.iso', flag, 'Invalid isolated Storage wait'),
                (FIXTURE, CONFIG, TARGET, flag + ['--allow-idle-one-shot'], 'matching explicit authorization'),
            ]
            source = CONFIG.read_text(encoding='utf-8')
            irq = 'yuanxiangos.storage_irq=msix'
            apic = 'yuanxiangos.irq=apic'
            assert source.count(irq) == source.count(apic) == 2
            variants = [source.replace(irq, ''), source.replace(irq, '', 1),
                        source.replace(irq, irq + ' ' + irq, 1),
                        source.replace(irq, 'yuanxiangos.storage_irq=poll'),
                        source.replace(irq, irq + ' yuanxiangos.storage_irq=poll', 1),
                        source.replace(irq, irq + '-invalid'), source.replace(apic, ''),
                        source.replace(apic, '', 1), source.replace(apic, 'yuanxiangos.irq=pic'),
                        source.replace(apic, apic + ' yuanxiangos.irq=pic', 1)]
            for index, content in enumerate(variants):
                config = temp / ('case-%d.cfg' % index)
                config.write_text(content, encoding='utf-8')
                cases.append((FIXTURE, config, TARGET, flag, 'Invalid Storage IRQ boot authorization'))
            cases.append((WAIT, CONFIG, WORK.parent / 'storage-wait/desktop.iso', flag, 'Storage IRQ authorization is forbidden'))
            for kernel, grub, target, flags, expected in cases:
                reject([sys.executable, 'sdk/build/package_iso.py', '--arch', 'x86_64', '--kernel', str(kernel), '--grub', str(grub), '--output', str(target), *flags], expected)
                passed += 1
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, ('Protected artifact changed', path)
        print('[PASS] Protected artifacts unchanged:', len(before))
    assert passed == 28, passed
    print('[PASS] Storage MSI-X build/package isolation 28/28')


if __name__ == '__main__':
    main()
