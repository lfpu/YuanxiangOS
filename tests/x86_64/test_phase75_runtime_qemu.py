"""Run the ordinary Phase 7.5 runtime matrix without overwriting historical evidence."""
import argparse
from pathlib import Path
import test_runtime_qemu as runtime


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware-directory', required=True, type=Path)
    args = parser.parse_args()
    runtime.WORK = runtime.ROOT / 'build/phase75-regression'
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    firmwares = (None, args.firmware_directory / 'edk2-x86_64-code.fd',
                 args.firmware_directory / 'edk2-i386-code.fd')
    for firmware in firmwares:
        if firmware is not None and not firmware.is_file():
            parser.error('Firmware not found: ' + str(firmware))
    count = 0
    for firmware in firmwares:
        for mode in ('desktop', 'headless'):
            for network in (False, True):
                runtime.run_case(args.qemu, mode, network, firmware=firmware,
                                 runtime_probe=True, virtio_net=bool(firmware and network))
                count += 1
    forbidden = ('[UPDATE-FIXTURE]', '[UPDATE-STORAGE-FIXTURE]',
                 '[UPDATE-EXECUTION-FIXTURE]', '[WEB-MANAGEMENT-FIXTURE]',
                 '[BLOCK-WRITE-FIXTURE]', '[TLS-RUNTIME-PROBE]')
    for firmware in firmwares:
        for mode in ('desktop', 'headless'):
            for network in (False, True):
                prefix = mode + ('-network' if network else '-nonet') + ('-' + firmware.stem if firmware else '-bios')
                logs = [path for path in runtime.WORK.glob(prefix + '*.log') if not path.name.endswith('.stderr.log')]
                assert logs, prefix
                for log in logs:
                    text = log.read_text(errors='replace')
                    for marker in forbidden:
                        assert marker not in text, (log, marker)
    print('PASS: Phase 7.5 ordinary runtime matrix', str(count) + '/12', flush=True)


if __name__ == '__main__':
    main()
