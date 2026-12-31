"""Validate the isolated multi-AP ELF with bounded path-access retries.

Retry only grub-file exit 7 reporting a missing file after replacement.
Never retry or accept an invalid Multiboot2 header or other failure.
"""
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXPECTED = ROOT / 'build/ap-multi/x86_64/kernel.bin'
SMP_EXPECTED = ROOT / 'build/smp-sync/x86_64/kernel.bin'


def main():
    if len(sys.argv) != 2:
        raise SystemExit('Exactly one isolated kernel path is required')
    path = Path(sys.argv[1]).resolve()
    if path not in (EXPECTED, SMP_EXPECTED):
        raise SystemExit('Invalid isolated multi-AP or SMP kernel path')
    deadline = time.monotonic() + 5.0
    retries = 0
    while True:
        result = subprocess.run(['grub-file', '--is-x86-multiboot2', str(path)],
                                capture_output=True, text=True)
        if result.returncode == 0:
            print(f'[PASS] grub-file Multiboot2 validation; path-access retries={retries}', flush=True)
            return
        diagnostic = result.stdout + result.stderr
        transient = (result.returncode == 7 and 'No such file or directory' in diagnostic
                     and str(path) in diagnostic)
        if not transient or time.monotonic() >= deadline:
            sys.stderr.write(diagnostic)
            raise SystemExit(result.returncode)
        retries += 1
        print(f'[WARN] Temporary ELF path access failure; retry {retries}', flush=True)
        time.sleep(0.1)


if __name__ == '__main__':
    main()
