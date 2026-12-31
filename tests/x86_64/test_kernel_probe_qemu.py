"""Run the standalone AMD64 kernel probe in an isolated QEMU process."""
import argparse
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    args = parser.parse_args()
    work = ROOT / 'build/x86_64-probe'
    serial = work / 'probe-serial.log'
    serial.write_bytes(b'')
    command = [args.qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1', '-cdrom', str(work / 'probe.iso'), '-boot', 'd', '-display', 'none', '-monitor', 'none', '-serial', 'file:' + str(serial), '-nic', 'none', '-no-reboot', '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x04']
    result = subprocess.run(command, capture_output=True, timeout=60)
    text = serial.read_text(errors='replace')
    print(text)
    required = ['[BOOTINFO] PASS', '[PMM64] PASS', '[VMM64] PASS', '[FS64] PASS', '[PROCESS64] PASS', '[CAPABILITY] PROCESS LIFECYCLE SELF TEST PASS', '[SYSTEM-QUERY] CPL3 VALIDATION PASS', '[ELF64-EXEC] PASS', '[RELA64] PASS', '[MODULE64] PASS', '[MANIFEST64] PASS', '[X64] PASS']
    missing = [marker for marker in required if marker not in text]
    if result.returncode != 33 or missing or 'FAIL:' in text:
        raise RuntimeError('Kernel probe failed: exit=' + str(result.returncode) + ', missing=' + repr(missing) + ', stderr=' + result.stderr.decode(errors='replace'))
    print('[PASS] Standalone AMD64 kernel probe and production filesystem integration')


if __name__ == '__main__':
    main()
