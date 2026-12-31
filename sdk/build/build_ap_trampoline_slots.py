"""Assemble seven independent AP startup images without executing them."""
import hashlib
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/ap-startup/multi-slots'
SOURCE = ROOT / 'kernel/arch/x86/ap_trampoline64.asm'
BASE = 0x70000
SLOTS = 7
PAGE_BYTES = 4096
CONTEXT_OFFSET = 0xE00


def assemble(address, output):
    subprocess.run(['nasm', '-f', 'bin', '-Wall', '-Werror',
                    f'-DBASE=0x{address:X}', str(SOURCE), '-o', str(output)],
                   cwd=ROOT, check=True)
    image = output.read_bytes()
    assert len(image) == CONTEXT_OFFSET
    return image


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    images = []
    for index in range(SLOTS):
        address = BASE + index * PAGE_BYTES
        output = WORK / f'trampoline-{address:05x}.bin'
        image = assemble(address, output)
        images.append(image)
        print(f'[PASS] Slot {index + 1}: physical=0x{address:05X}, SIPI=0x{address >> 12:02X}, bytes={len(image)}, sha256={hashlib.sha256(image).hexdigest()}', flush=True)
    assert len(set(images)) == SLOTS, 'Startup images must contain distinct absolute addresses'
    baseline = WORK / 'trampoline-default.bin'
    subprocess.run(['nasm', '-f', 'bin', '-Wall', '-Werror', str(SOURCE),
                    '-o', str(baseline)], cwd=ROOT, check=True)
    assert baseline.read_bytes() == images[0], 'Default single-AP image differs from slot zero'
    previous = ROOT / 'build/ap-startup/x86_64/ap_trampoline64.bin'
    if previous.is_file():
        assert baseline.read_bytes() == previous.read_bytes(), 'Previously accepted single-AP image changed'
    rejected = WORK / 'invalid.bin'
    for address in (0, 0x6F000, 0x70001, 0x77000, 0xA0000):
        if rejected.exists():
            rejected.unlink()
        result = subprocess.run(['nasm', '-f', 'bin', '-Wall', '-Werror',
                                 f'-DBASE=0x{address:X}', str(SOURCE), '-o', str(rejected)],
                                cwd=ROOT, capture_output=True, text=True)
        assert result.returncode != 0, address
        assert 'Invalid isolated AP startup slot address' in result.stderr, result.stderr
        assert not rejected.exists(), address
    combined = WORK / 'trampoline-slots.bin'
    combined.write_bytes(b''.join(images))
    assert combined.stat().st_size == SLOTS * CONTEXT_OFFSET
    print('[PASS] Seven independent trampoline variants, default compatibility and five invalid-address rejections', flush=True)


if __name__ == '__main__':
    main()
