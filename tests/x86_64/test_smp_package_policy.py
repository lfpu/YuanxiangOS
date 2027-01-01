"""Reject unauthorized SMP images without modifying protected artifacts."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/smp-sync'
AP_WORK = ROOT / 'build/runtime-acceptance/ap-startup'
SMP = ROOT / 'build/smp-sync/x86_64/kernel.bin'
NORMAL = ROOT / 'build/x86_64/kernel.bin'
SINGLE = ROOT / 'build/ap-startup/x86_64/kernel.bin'
MULTI = ROOT / 'build/ap-multi/x86_64/kernel.bin'
AUTH = ['--allow-ap-startup', '--allow-ap-multi-prepare',
        '--allow-ap-multi-memory', '--allow-ap-multi-context',
        '--allow-ap-multi-execute', '--allow-smp-sync']


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None


def main():
    protected = [NORMAL, SINGLE, MULTI, SMP, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso']
    protected.extend(sorted(AP_WORK.rglob('*.iso')))
    protected.extend(sorted(WORK.rglob('*.iso')))
    before = {path: digest(path) for path in protected}
    assert all(before.values())
    config = WORK / 'desktop.cfg'
    output = WORK / 'desktop.iso'
    source = config.read_text(encoding='utf-8')
    ap_token = 'yuanxiangos.ap_startup=smp-sync'
    smp_token = 'yuanxiangos.smp_acceptance=1'
    assert source.count(ap_token) == source.count(smp_token) == 2
    passed = 0
    try:
        with tempfile.TemporaryDirectory(prefix='smp-policy-', dir=WORK) as folder:
            temporary = Path(folder)
            copied = temporary / 'kernel.bin'
            copied.write_bytes(SMP.read_bytes())
            wrong_output = temporary / 'desktop.iso'
            cases = []
            for flag in AUTH:
                cases.append(('missing ' + flag, SMP, config, output,
                              [item for item in AUTH if item != flag], 'SMP'))
            cases.extend([
                ('no authorization', SMP, config, output, [], 'SMP kernel requires'),
                ('SMP authorization alone', SMP, config, output, [AUTH[-1]], 'requires all multi-AP startup prerequisites'),
                ('normal kernel', NORMAL, config, output, AUTH, 'SMP kernel requires'),
                ('single AP kernel', SINGLE, config, output, AUTH, 'SMP kernel requires'),
                ('multi AP kernel', MULTI, config, output, AUTH, 'SMP kernel requires'),
                ('copied SMP kernel', copied, config, output, AUTH, 'Invalid isolated AP startup kernel'),
                ('wrong output directory', SMP, config, wrong_output, AUTH, 'dedicated acceptance directory'),
                ('wrong output filename', SMP, config, WORK / 'invalid.iso', AUTH, 'dedicated acceptance directory'),
                ('existing multi AP ISO', SMP, config, AP_WORK / 'multi-execute/desktop.iso', AUTH, 'dedicated acceptance directory'),
                ('existing production ISO', SMP, config, ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', AUTH, 'dedicated acceptance directory'),
                ('conflicting single execute', SMP, config, output, AUTH + ['--allow-ap-execute'], 'forbids conflicting'),
                ('conflicting single timeout', SMP, config, output, AUTH + ['--allow-ap-timeout'], 'forbids conflicting'),
                ('conflicting multi timeout', SMP, config, output, AUTH + ['--allow-ap-multi-timeout'], 'forbids conflicting'),
                ('conflicting watchdog', SMP, config, output, AUTH + ['--allow-watchdog-fault'], 'conflicting authorization'),
                ('conflicting block write', SMP, config, output, AUTH + ['--allow-block-write'], 'conflicting authorization'),
                ('wrong architecture', SMP, config, output, AUTH + ['--arch', 'i386'], 'Invalid isolated AP startup kernel'),
            ])
            mutations = [
                ('missing SMP token', source.replace(smp_token, ''), 'SMP synchronization requires explicit authorization'),
                ('partial SMP token', source.replace(smp_token, '', 1), 'SMP synchronization requires explicit authorization'),
                ('duplicate SMP token', source.replace(smp_token, smp_token + ' ' + smp_token, 1), 'SMP synchronization requires explicit authorization'),
                ('malformed SMP token', source.replace(smp_token, smp_token + '-invalid'), 'SMP synchronization requires explicit authorization'),
                ('disabled SMP token', source.replace(smp_token, 'yuanxiangos.smp_acceptance=0'), 'SMP synchronization requires explicit authorization'),
                ('conflicting SMP token', source.replace(smp_token, smp_token + ' yuanxiangos.smp_acceptance=0', 1), 'SMP synchronization requires explicit authorization'),
                ('missing startup token', source.replace(ap_token, ''), 'AP startup fixture requires explicit authorization'),
                ('partial startup token', source.replace(ap_token, '', 1), 'AP startup fixture requires explicit authorization'),
                ('duplicate startup token', source.replace(ap_token, ap_token + ' ' + ap_token, 1), 'AP startup fixture requires explicit authorization'),
                ('malformed startup token', source.replace(ap_token, ap_token + '-invalid'), 'AP startup fixture requires explicit authorization'),
                ('conflicting startup token', source.replace(ap_token, ap_token + ' yuanxiangos.ap_startup=multi-execute', 1), 'AP startup fixture requires explicit authorization'),
                ('without APIC', source.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'), 'requires APIC and runtime probe'),
                ('without runtime probe', source.replace('yuanxiangos.runtime_probe=1', ''), 'requires APIC and runtime probe'),
                ('conflicting boot fault', source.replace(smp_token, smp_token + ' yuanxiangos.watchdogfault=stall'), 'Conflicting AP startup boot authorization'),
            ]
            for index, (name, text, expected) in enumerate(mutations):
                changed = temporary / ('case-' + str(index) + '.cfg')
                changed.write_text(text, encoding='utf-8')
                cases.append((name, SMP, changed, output, AUTH, expected))
            normal_config = temporary / 'normal.cfg'
            normal_config.write_text(source.replace(ap_token, ''), encoding='utf-8')
            cases.append(('SMP token in normal image', NORMAL, normal_config, wrong_output, [], 'SMP boot authorization is forbidden'))
            multi_config = temporary / 'multi.cfg'
            multi_config.write_text(source.replace(ap_token, 'yuanxiangos.ap_startup=multi-execute'), encoding='utf-8')
            cases.append(('SMP token in existing multi-execute image', MULTI, multi_config, AP_WORK / 'multi-execute/desktop.iso', AUTH[:-1], 'SMP boot authorization is forbidden'))
            timeout_token = 'yuanxiangos.smp_tlb_timeout=1'
            timeout_flag = '--allow-smp-tlb-timeout'
            timeout_auth = AUTH + [timeout_flag]
            timeout_root = WORK / 'tlb-timeout'
            timeout_output = timeout_root / 'desktop.iso'
            timeout_config = timeout_root / 'desktop.cfg'
            timeout_source = timeout_config.read_text(encoding='utf-8')
            assert timeout_source.count(timeout_token) == 2
            cases.extend([
                ('timeout flag without SMP authorization', SMP, timeout_config, timeout_output,
                 AUTH[:-1] + [timeout_flag], 'TLB timeout requires isolated SMP synchronization authorization'),
                ('timeout flag with production kernel', NORMAL, timeout_config, timeout_output,
                 timeout_auth, 'TLB timeout requires isolated SMP synchronization authorization'),
                ('timeout flag with multi AP kernel', MULTI, timeout_config, timeout_output,
                 timeout_auth, 'TLB timeout requires isolated SMP synchronization authorization'),
                ('timeout image targeting normal SMP output', SMP, timeout_config, output,
                 timeout_auth, 'dedicated acceptance directory'),
                ('timeout image targeting production output', SMP, timeout_config,
                 ROOT / 'build/x86_64/yuanxiangos-hybrid.iso', timeout_auth, 'dedicated acceptance directory'),
                ('timeout directory without timeout flag', SMP, timeout_config, timeout_output,
                 AUTH, 'dedicated acceptance directory'),
                ('timeout token without timeout flag', SMP, timeout_config, output,
                 AUTH, 'TLB timeout boot authorization is forbidden'),
                ('timeout flag without timeout token', SMP, config, timeout_output,
                 timeout_auth, 'TLB timeout requires explicit authorization'),
                ('timeout with conflicting AP timeout', SMP, timeout_config, timeout_output,
                 timeout_auth + ['--allow-ap-multi-timeout'], 'forbids conflicting'),
                ('timeout with conflicting watchdog authorization', SMP, timeout_config, timeout_output,
                 timeout_auth + ['--allow-watchdog-fault'], 'conflicting authorization'),
            ])
            timeout_mutations = [
                ('partial timeout token', timeout_source.replace(timeout_token, '', 1)),
                ('duplicate timeout token', timeout_source.replace(timeout_token, timeout_token + ' ' + timeout_token, 1)),
                ('malformed timeout token', timeout_source.replace(timeout_token, timeout_token + '-invalid')),
                ('disabled timeout token', timeout_source.replace(timeout_token, 'yuanxiangos.smp_tlb_timeout=0')),
                ('conflicting timeout token', timeout_source.replace(timeout_token, timeout_token + ' yuanxiangos.smp_tlb_timeout=0', 1)),
                ('misspelled timeout token', timeout_source.replace(timeout_token, 'yuanxiangos.smp_tlb_timeout_extra=1')),
            ]
            for index, (name, text) in enumerate(timeout_mutations):
                changed = temporary / ('timeout-case-' + str(index) + '.cfg')
                changed.write_text(text, encoding='utf-8')
                cases.append((name, SMP, changed, timeout_output, timeout_auth,
                              'TLB timeout requires explicit authorization'))
            for name, kernel, grub, target, flags, expected in cases:
                result = subprocess.run([sys.executable, 'sdk/build/package_iso.py',
                                         '--arch', 'x86_64', '--kernel', str(kernel),
                                         '--grub', str(grub), '--output', str(target),
                                         *flags], cwd=ROOT, capture_output=True, text=True)
                diagnostic = result.stdout + result.stderr
                assert result.returncode != 0, 'Unexpected authorization: ' + name
                assert expected in diagnostic, (name, expected, diagnostic)
                assert not wrong_output.exists()
                assert not (WORK / 'invalid.iso').exists()
                passed += 1
                print('[PASS]', name, flush=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, 'Protected artifact changed: ' + str(path)
        print('[PASS] Protected artifacts unchanged:', len(before))
    print('[PASS] SMP packaging isolation %d/%d' % (passed, len(cases)))


if __name__ == '__main__':
    main()
