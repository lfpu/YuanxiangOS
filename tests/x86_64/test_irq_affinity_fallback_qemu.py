"""Verify PIC and unavailable-ACPI APIC fallback using current affinity images."""
import argparse
from pathlib import Path
import test_runtime_qemu as runtime


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', required=True, type=Path)
    args = parser.parse_args()
    base = runtime.ROOT / 'build/runtime-acceptance/irq-affinity/pic-fallback'
    passed = 0
    for policy, firmware, fallback in (('pic', None, False),
                                        ('pic', args.firmware.resolve(), False),
                                        ('apic', None, True)):
        runtime.WORK = base / policy
        for mode in ('desktop', 'headless'):
            for network in (False, True):
                runtime.run_case(args.qemu, mode, network, firmware=firmware,
                                 runtime_probe=True, expect_apic_fallback=fallback)
                name = mode + ('-network' if network else '-nonet')
                name += '-' + (firmware.stem if firmware else 'bios')
                if fallback:
                    name += '-apic-fallback'
                text = (runtime.WORK / (name + '.log')).read_text(errors='replace')
                assert 'THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED' not in text, name
                assert 'BSP ROUTE READBACK FAILED' not in text, name
                assert 'UNAUTHORIZED TARGET ACCEPTED' not in text, name
                assert 'APIC BACKEND ACTIVE' not in text, name
                assert 'IDLE-ONE-SHOT-FIXTURE' not in text, name
                assert 'RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP' in text, name
                passed += 1
                print('[PIC-FALLBACK-PASS]', policy, name, flush=True)
    assert passed == 12
    print('PASS: IRQ affinity PIC and APIC fallback 12/12', flush=True)


if __name__ == '__main__':
    main()
