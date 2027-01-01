"""Final ordinary AMD64 runtime matrix using current production payloads."""
import argparse
import hashlib
from pathlib import Path
import test_runtime_qemu as runtime


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware-directory', required=True, type=Path)
    parser.add_argument('--firmware', choices=('bios', 'x64', 'ia32', 'all'), default='all')
    args = parser.parse_args()
    runtime.WORK = runtime.ROOT / 'build/unified-runtime/final'
    production = runtime.ROOT / 'build/x86_64/yuanxiangos-hybrid.iso'
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    baseline = digest(production)
    assert digest(runtime.WORK / 'desktop.iso') == baseline
    assert (runtime.WORK / 'headless.iso').is_file()
    firmwares = {'bios': None, 'x64': args.firmware_directory / 'edk2-x86_64-code.fd', 'ia32': args.firmware_directory / 'edk2-i386-code.fd'}
    selected = tuple(firmwares) if args.firmware == 'all' else (args.firmware,)
    count = 0
    for name in selected:
        firmware = firmwares[name]
        for mode in ('desktop', 'headless'):
            for network in (False, True):
                runtime.run_case(args.qemu, mode, network, firmware=firmware,
                                 runtime_probe=False, virtio_net=bool(firmware and network))
                count += 1
    assert digest(production) == baseline
    print('PASS: final production runtime matrix', str(count) + '/' + str(len(selected)*4), flush=True)


if __name__ == '__main__':
    main()
