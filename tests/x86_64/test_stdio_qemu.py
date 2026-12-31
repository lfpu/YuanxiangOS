"""Require real Ring3 standard streams and full runtime regression."""
import argparse
from pathlib import Path
import test_runtime_qemu as runtime


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    args = parser.parse_args()
    runtime.WORK = runtime.ROOT / 'build/unified-runtime/stdio'
    for mode in ('desktop', 'headless'):
        for network in (False, True):
            runtime.run_case(args.qemu, mode, network, args.firmware)
    print('[PASS] Standard streams, Startup ABI and ordinary runtime acceptance 4/4')


if __name__ == '__main__':
    main()
