"""Build isolated BIOS QEMU AP startup prerequisite acceptance images."""
import argparse
import hashlib
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/ap-startup'
KERNEL = ROOT / 'build/ap-startup/x86_64/kernel.bin'
PRODUCTION = ROOT / 'build/x86_64/kernel.bin'


def digest(path):
    return hashlib.sha256(path.read_bytes()).digest() if path.is_file() else None


def verify_fixture_elf(binary, slots=1):
    """Reject malformed or overlapping low-memory loader segments."""
    assert len(binary) >= 64
    assert binary[:7] == b'\x7fELF\x02\x01\x01'
    header = struct.unpack_from('<16sHHIQQQIHHHHHH', binary)
    assert header[1] == 2 and header[2] == 62
    entry, phoff = header[4], header[5]
    phentsize, phnum = header[9], header[10]
    assert entry >= 0x100000
    assert phentsize == 56 and 0 < phnum <= 32
    assert phoff + phnum * phentsize <= len(binary)
    low_segments = []
    for index in range(phnum):
        kind, flags, offset, vaddr, paddr, filesz, memsz, align = struct.unpack_from(
            '<IIQQQQQQ', binary, phoff + index * phentsize)
        if kind != 1:
            continue
        assert filesz <= memsz and offset + filesz <= len(binary)
        assert paddr + memsz <= 0x100000000
        assert vaddr == paddr
        if paddr < 0x100000:
            low_segments.append((flags, offset, paddr, filesz, memsz, align))
    assert len(low_segments) == 1, low_segments
    flags, offset, paddr, filesz, memsz, align = low_segments[0]
    assert slots in (1, 7)
    size = slots * 4096
    assert (flags, paddr, filesz, memsz, align) == (6, 0x70000, size, size, 4096)
    assert offset % 4096 == 0
    expected = bytes((0xA5 ^ i ^ (i >> 8) ^ (slot * 0x1D)) & 0xFF
                     for slot in range(slots) for i in range(4096))
    assert binary[offset:offset + filesz] == expected
    print(f'[PASS] Dedicated ELF loader region: 0x70000-0x{0x70000 + size - 1:x}, {size} bytes, RW, non-executable', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--execute', action='store_true', help='Build the explicit one-AP execution acceptance images')
    modes.add_argument('--timeout', action='store_true', help='Build isolated AP handshake timeout acceptance images')
    modes.add_argument('--multi-prepare', action='store_true', help='Build read-only seven-page loader acceptance images')
    modes.add_argument('--multi-memory', action='store_true', help='Build independent unpublished AP page write and restore acceptance images')
    modes.add_argument('--multi-context', action='store_true', help='Build independent unpublished AP context preparation images')
    modes.add_argument('--multi-execute', action='store_true', help='Build isolated sequential multi-AP startup and parking images')
    modes.add_argument('--multi-timeout', action='store_true', help='Build isolated multi-AP handshake timeout acceptance images')
    args = parser.parse_args()
    multi_timeout = args.multi_timeout
    multi_execute = args.multi_execute or multi_timeout
    multi_context = args.multi_context or multi_execute
    multi_memory = args.multi_memory or multi_context
    args.multi_prepare = args.multi_prepare or multi_memory
    work = (WORK / 'multi-timeout' if multi_timeout else WORK / 'multi-execute' if multi_execute else WORK / 'multi-context' if multi_context else WORK / 'multi-memory' if multi_memory else WORK / 'multi-prepare' if args.multi_prepare else WORK / 'timeout' if args.timeout else
            WORK / 'execute' if args.execute else WORK)
    kernel = ROOT / 'build/ap-multi/x86_64/kernel.bin' if args.multi_prepare else KERNEL
    boot_option = ('yuanxiangos.ap_startup=multi-timeout' if multi_timeout else
                   'yuanxiangos.ap_startup=multi-execute' if multi_execute else
                   'yuanxiangos.ap_startup=multi-context' if multi_context else
                   'yuanxiangos.ap_startup=multi-memory' if multi_memory else
                   'yuanxiangos.ap_startup=multi-prepare' if args.multi_prepare else
                   'yuanxiangos.ap_startup=timeout' if args.timeout else
                   'yuanxiangos.ap_startup=execute' if args.execute else 'yuanxiangos.ap_startup=fixture')
    package_options = ['--allow-ap-startup']
    if args.multi_prepare:
        package_options.append('--allow-ap-multi-prepare')
    if multi_memory:
        package_options.append('--allow-ap-multi-memory')
    if multi_context:
        package_options.append('--allow-ap-multi-context')
    if multi_execute:
        package_options.append('--allow-ap-multi-execute')
    if multi_timeout:
        package_options.append('--allow-ap-multi-timeout')
    if args.execute or args.timeout:
        package_options.append('--allow-ap-execute')
    if args.timeout:
        package_options.append('--allow-ap-timeout')
    production_digest = digest(PRODUCTION)
    production_iso = ROOT / 'build/x86_64/yuanxiangos-hybrid.iso'
    production_iso_digest = digest(production_iso)
    work.mkdir(parents=True, exist_ok=True)
    single_digest = digest(KERNEL) if args.multi_prepare else None
    make_options = ['OUT=build/ap-multi/x86_64', 'AP_MULTI_FIXTURE=1'] if args.multi_prepare else ['OUT=build/ap-startup/x86_64']
    subprocess.run(['make', '-f', 'Makefile.x86_64', '-j4', *make_options,
                    'AP_STARTUP_FIXTURE=1', 'ACPI_QEMU_FIXTURE=1', 'all', 'apps'], cwd=ROOT, check=True)
    binary = kernel.read_bytes()
    verify_fixture_elf(binary, 7 if args.multi_prepare else 1)
    subprocess.run(['grub-file', '--is-x86-multiboot2', str(kernel)], cwd=ROOT, check=True)
    if args.multi_prepare:
        assert b'[AP-MULTI-PREPARE] ALL SEVEN LOADER PAGES VERIFIED; READ ONLY' in binary
        assert b'[AP-MULTI-PREPARE] DENIED OR FAILED; NO AP STARTED' in binary
    else:
        trampoline = (kernel.parent / 'ap_trampoline64.bin').read_bytes()
        assert len(trampoline) == 0xE00
        assert trampoline in binary
        assert b'[AP-PREPARE] TRAMPOLINE CONTEXT PASS; UNARMED; RESOURCES RECLAIMED' in binary
        print('[PASS] Embedded AP trampoline and preparation test verified', flush=True)
        assert b'[AP-BOOT-PAGE] LOADER PAYLOAD VERIFIED; READ ONLY' in binary
        assert b'[AP-STARTUP-FIXTURE] PREREQUISITES READY; NO AP STARTED' in binary
        assert b'[AP-STARTUP-FIXTURE] PREREQUISITES UNAVAILABLE; BSP RETAINED' in binary
    template = (ROOT / 'bootloader/grub64.cfg').read_text(encoding='utf-8')
    applications = ['build/applications/x86_64/' + name + '.xap' for name in
                    ('Counter', 'UserProbe', 'CounterUser', 'ColorDemo', 'Terminal', 'SSHService', 'ShellWorker')]
    for mode, entry in (('desktop', 0), ('headless', 5)):
        text = template.replace('set default=0', 'set default=' + str(entry), 1)
        text = text.replace('set timeout=3', 'set timeout=0', 1)
        lines = text.splitlines(keepends=True)
        modified = 0
        for i, line in enumerate(lines):
            if 'multiboot2 /boot/kernel.bin' in line and ';' in line:
                lines[i] = line.replace(';', ' ' + boot_option + ' yuanxiangos.irq=apic yuanxiangos.runtime_probe=1;', 1)
                modified += 1
        assert modified == 2
        config = work / (mode + '.cfg')
        config.write_text(''.join(lines), encoding='utf-8')
        subprocess.run(['python3', 'sdk/build/package_iso.py', '--arch', 'x86_64',
                        '--kernel', str(kernel), '--grub', str(config),
                        '--output', str(work / (mode + '.iso')),
                        *package_options, *applications], cwd=ROOT, check=True)
    assert digest(PRODUCTION) == production_digest
    assert digest(production_iso) == production_iso_digest
    if args.multi_prepare:
        assert digest(KERNEL) == single_digest
        print('[PASS] Single-AP acceptance kernel unchanged', flush=True)
    print('[PASS] Isolated AP prerequisite images; production artifacts unchanged')
    if multi_timeout:
        print('WARNING: isolated BIOS QEMU multi-AP handshake timeout experiment; never deploy')
    elif multi_execute:
        print('WARNING: isolated BIOS QEMU sequential multi-AP execution; APs parked only; never deploy')
    elif multi_context:
        print('WARNING: isolated multi-AP context preparation; all contexts unarmed; no publication or AP startup authorized')
    elif multi_memory:
        print('WARNING: isolated multi-AP write and restore acceptance; no publication or AP startup authorized')
    elif args.multi_prepare:
        print('WARNING: seven-page read-only loader acceptance; no AP startup authorized')
    elif args.timeout:
        print('WARNING: isolated BIOS QEMU AP handshake timeout experiment; never deploy')
    elif args.execute:
        print('WARNING: isolated BIOS QEMU one-AP execution experiment; never deploy')
    else:
        print('WARNING: preparation-only fixture; AP execution not authorized')


if __name__ == '__main__':
    main()
