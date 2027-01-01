"""Verify isolated SMP build paths and preservation of existing artifacts."""
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROTECTED = [
    ROOT / 'build/x86_64/kernel.bin',
    ROOT / 'build/x86_64/yuanxiangos-hybrid.iso',
    ROOT / 'build/ap-startup/x86_64/kernel.bin',
    ROOT / 'build/ap-multi/x86_64/kernel.bin',
]
PROTECTED.extend(sorted((ROOT / 'build/runtime-acceptance/ap-startup').rglob('*.iso')))
SMP = ROOT / 'build/smp-sync/x86_64/kernel.bin'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None


def main():
    before = {path: digest(path) for path in PROTECTED}
    assert all(before.values()), 'Missing protected baseline artifact'
    try:
        for script in ('fix_ap_multi_elf_layout.py', 'verify_ap_multi_multiboot.py'):
            for path in PROTECTED[:3]:
                result = subprocess.run(
                    [sys.executable, str(ROOT / 'sdk/build' / script), str(path)],
                    cwd=ROOT, capture_output=True, text=True)
                assert result.returncode != 0, (script, path, result.stdout)
                assert 'path' in result.stdout + result.stderr
                assert digest(path) == before[path]
                print('[PASS] Protected path rejected:', script, path.relative_to(ROOT))
        invalid_builds = [
            (['SMP_FIXTURE=1'], 'requires AP_STARTUP_FIXTURE=1'),
            (['SMP_FIXTURE=1', 'AP_STARTUP_FIXTURE=1'], 'requires AP_MULTI_FIXTURE=1'),
            (['SMP_FIXTURE=1', 'AP_STARTUP_FIXTURE=1', 'AP_MULTI_FIXTURE=1',
              'ACPI_QEMU_FIXTURE=1', 'OUT=build/ap-multi/x86_64'],
             'requires OUT=build/smp-sync/x86_64'),
            (['SMP_FIXTURE=1', 'AP_STARTUP_FIXTURE=1', 'AP_MULTI_FIXTURE=1',
              'OUT=build/smp-sync/x86_64'], 'requires the explicit legacy QEMU ACPI fixture'),
        ]
        for options, expected in invalid_builds:
            result = subprocess.run(['make', '-f', 'Makefile.x86_64', '-n', *options, 'all'],
                                    cwd=ROOT, capture_output=True, text=True)
            assert result.returncode != 0
            assert expected in result.stdout + result.stderr, result.stdout + result.stderr
            print('[PASS] Invalid SMP build configuration rejected:', expected)
        subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4',
                        'OUT=build/smp-sync/x86_64', 'SMP_FIXTURE=1',
                        'AP_STARTUP_FIXTURE=1', 'AP_MULTI_FIXTURE=1',
                        'ACPI_QEMU_FIXTURE=1', 'all'], cwd=ROOT, check=True)
        dependency_file = SMP.parent / 'platform/smp_runtime_ipi.d'
        dependencies = dependency_file.read_text(encoding='utf-8')
        for header in ('smp_runtime_ipi.h', 'smp_tlb_fixture.h',
                       'tlb_leaf_transition.h', 'address_space_activity.h'):
            assert header in dependencies, ('Missing SMP header dependency', header)
        object_path = 'build/smp-sync/x86_64/platform/smp_runtime_ipi.o'
        # Freeze the already validated configuration stamp during dry-run.
        # FORCE_CONFIG otherwise makes make -n predict a stamp update even
        # when the actual recipe would preserve its timestamp using cmp.
        options = ['make', '-f', 'Makefile.x86_64', '-n',
                   '-o', 'build/smp-sync/x86_64/.build-config',
                   'OUT=build/smp-sync/x86_64', 'SMP_FIXTURE=1',
                   'AP_STARTUP_FIXTURE=1', 'AP_MULTI_FIXTURE=1',
                   'ACPI_QEMU_FIXTURE=1']
        baseline = subprocess.run([*options, object_path], cwd=ROOT,
                                  capture_output=True, text=True, check=True)
        compile_marker = '-c kernel/platform/smp_runtime_ipi.cpp'
        assert compile_marker not in baseline.stdout, 'Unexpected baseline recompilation'
        for header in ('kernel/platform/smp_runtime_ipi.h',
                       'kernel/platform/smp_tlb_fixture.h',
                       'kernel/memory/tlb_leaf_transition.h',
                       'kernel/memory/address_space_activity.h'):
            # GCC preserves relative include components such as platform/../
            # in generated dependency files. GNU Make -W must use the exact
            # prerequisite spelling rather than its normalized filesystem path.
            candidates = [token for token in dependencies.replace('\\\n', ' ').split()
                          if token.endswith('.h') and
                          (ROOT / token).resolve() == (ROOT / header).resolve()]
            assert candidates, ('Missing exact prerequisite', header)
            result = subprocess.run([*options, '-W', candidates[0], object_path],
                                    cwd=ROOT, capture_output=True, text=True, check=True)
            assert compile_marker in result.stdout, ('Stale SMP object dependency', header)
            print('[PASS] SMP incremental header dependency:', header)
        data = SMP.read_bytes()
        assert b'[SMP-SYNC-FIXTURE] AUTHORIZED; INDEPENDENT WORK GATE REQUIRED' in data
        assert b'[SMP-SYNC-FIXTURE] DENIED; NO AP STARTED' in data
        assert b'[SMP-SYNC-FIXTURE]' not in PROTECTED[0].read_bytes()
        assert b'[SMP-SYNC-FIXTURE]' not in PROTECTED[2].read_bytes()
        assert b'[SMP-SYNC-FIXTURE]' not in PROTECTED[3].read_bytes()
        print('[PASS] SMP kernel marker isolation')
        subprocess.run([sys.executable, str(ROOT / 'sdk/build/verify_ap_multi_multiboot.py'),
                        str(SMP)], cwd=ROOT, check=True)
    finally:
        for path, expected in before.items():
            assert digest(path) == expected, 'Protected artifact changed: ' + str(path)
        print('[PASS] All protected production and AP acceptance artifacts unchanged:', len(before))
    print('[PASS] Independent SMP build isolation acceptance')


if __name__ == '__main__':
    main()
