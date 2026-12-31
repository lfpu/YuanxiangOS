"""Reorder file-backed ELF segments for the isolated multi-AP fixture.

Preserve virtual/physical addresses, segment contents and flags. GNU ld
places the low-address seven-page segment before the Multiboot2 header,
which would put that header outside GRUB's first-32-KiB search window.
Move the complete low-memory file payload to the end of the ELF file and
update all affected program and section file offsets. Never change the
production kernel or the single-AP acceptance kernel.
"""
import os
import time
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXPECTED = ROOT / 'build/ap-multi/x86_64/kernel.bin'
SMP_EXPECTED = ROOT / 'build/smp-sync/x86_64/kernel.bin'
SMP_MARKER = b'[SMP-SYNC-FIXTURE]'
EHDR = struct.Struct('<16sHHIQQQIHHHHHH')
PHDR = struct.Struct('<IIQQQQQQ')
SHDR = struct.Struct('<IIQQQQIIQQ')
PAGE = 4096
LOW_BASE = 0x70000
LOW_SIZE = 7 * PAGE


def reorder(binary):
    assert len(binary) >= EHDR.size
    eh = list(EHDR.unpack_from(binary))
    assert eh[0][:7] == b'\x7fELF\x02\x01\x01'
    assert eh[1:4] == [2, 62, 1]
    assert eh[4] == 0x101000
    phoff, shoff = eh[5:7]
    assert eh[8] == EHDR.size and eh[9] == PHDR.size and eh[11] == SHDR.size
    assert 0 < eh[10] <= 32 and 0 < eh[12] <= 256
    assert phoff + eh[10] * PHDR.size <= len(binary)
    assert shoff + eh[12] * SHDR.size <= len(binary)
    ph = [list(PHDR.unpack_from(binary, phoff + i * PHDR.size)) for i in range(eh[10])]
    sh = [list(SHDR.unpack_from(binary, shoff + i * SHDR.size)) for i in range(eh[12])]
    low = [i for i, p in enumerate(ph) if p[0] == 1 and p[4] < 0x100000]
    assert len(low) == 1
    index = low[0]
    p = ph[index]
    assert p[1] == 6 and p[3] == p[4] == LOW_BASE
    assert p[5] == p[6] == LOW_SIZE and p[7] == PAGE
    start = p[2]
    end = start + LOW_SIZE
    assert start == PAGE and end <= len(binary)
    payload = binary[start:end]
    expected = bytes((0xA5 ^ offset ^ (offset >> 8) ^ (slot * 0x1D)) & 0xFF
                     for slot in range(7) for offset in range(PAGE))
    assert payload == expected
    assert phoff + eh[10] * PHDR.size <= start
    assert shoff >= end
    old_segments = [binary[q[2]:q[2] + q[5]] for q in ph]
    for i, q in enumerate(ph):
        if i == index or not q[5]:
            continue
        assert q[2] + q[5] <= len(binary)
        assert q[2] + q[5] <= start or q[2] >= end
    low_sections = [i for i, s in enumerate(sh) if s[4] == start and s[5] == LOW_SIZE and s[3] == LOW_BASE]
    assert len(low_sections) == 1
    low_section = low_sections[0]
    for i, s in enumerate(sh):
        if i == low_section or s[1] == 8 or not s[5]:
            continue
        assert s[4] + s[5] <= len(binary)
        assert s[4] + s[5] <= start or s[4] >= end

    result = bytearray(binary[:start] + binary[end:])
    new_low = (len(result) + PAGE - 1) & ~(PAGE - 1)
    result.extend(bytes(new_low - len(result)))
    result.extend(payload)

    def shift(offset):
        if offset >= end:
            return offset - LOW_SIZE
        assert offset < start
        return offset

    for i, q in enumerate(ph):
        q[2] = new_low if i == index else shift(q[2])
        PHDR.pack_into(result, phoff + i * PHDR.size, *q)
        if q[0] == 1:
            assert q[2] % q[7] == q[3] % q[7]
            assert q[3] == q[4]
            assert bytes(result[q[2]:q[2] + q[5]]) == old_segments[i]
    eh[6] = shoff - LOW_SIZE
    for i, s in enumerate(sh):
        s[4] = new_low if i == low_section else shift(s[4])
        SHDR.pack_into(result, eh[6] + i * SHDR.size, *s)
    EHDR.pack_into(result, 0, *eh)

    # Validate the entire actual Multiboot2 header, not just magic bytes.
    magic = struct.pack('<I', 0xE85250D6)
    candidates = []
    for offset in range(0, min(32768, len(result)) - 15, 8):
        if result[offset:offset + 4] != magic:
            continue
        signature, architecture, length, checksum = struct.unpack_from('<IIII', result, offset)
        if architecture == 0 and length >= 24 and offset + length <= 32768 and (signature + architecture + length + checksum) & 0xFFFFFFFF == 0:
            candidates.append(offset)
    assert len(candidates) == 1, candidates
    assert bytes(result[new_low:new_low + LOW_SIZE]) == payload
    print(f'[PASS] Multiboot2 header offset=0x{candidates[0]:X}; low payload file offset=0x{new_low:X}; physical address=0x{LOW_BASE:X}; bytes={LOW_SIZE}', flush=True)
    return result


def main():
    if len(sys.argv) != 2:
        raise SystemExit('Exactly one isolated kernel path is required')
    path = Path(sys.argv[1]).resolve()
    allowed = (EXPECTED, SMP_EXPECTED)
    if path not in allowed:
        raise SystemExit('Refusing to modify a kernel outside the dedicated multi-AP or SMP build paths')
    binary = path.read_bytes()
    if (SMP_MARKER in binary) != (path == SMP_EXPECTED):
        raise SystemExit('SMP fixture marker does not match the isolated build path')
    if b'[AP-MULTI-PREPARE]' not in binary:
        raise SystemExit('Missing multi-AP fixture marker')
    updated = reorder(binary)
    temporary = path.with_suffix('.layout.tmp')
    with temporary.open('wb') as stream:
        stream.write(updated)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temporary, path)

    # WSL /mnt/c has exhibited transient path visibility failures after
    # replacement. Require the final path to expose the complete expected
    # bytes before handing the artifact to the next build command.
    deadline = time.monotonic() + 5.0
    while True:
        try:
            observed = path.read_bytes()
        except FileNotFoundError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.1)
            continue
        if observed != updated:
            raise RuntimeError('Final ELF content differs from validated replacement')
        break
    print('[PASS] Final ELF path readable; replacement content verified', flush=True)


if __name__ == '__main__':
    main()
