"""Firmware CPU discovery tests; never start auxiliary guest CPUs or attach host disks."""
import argparse
import re
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance'


def run_case(qemu, firmware, mode, cpus, expect_madt, expect_apic_probe=False):
    label = 'topology-' + mode + '-' + str(cpus) + 'cpu-' + (firmware.stem if firmware else 'bios')
    serial = WORK / (label + '.log')
    serial.write_bytes(b'')
    image = WORK / (mode + '.iso')
    if not image.is_file():
        raise RuntimeError('Missing acceptance image: ' + str(image))
    with tempfile.TemporaryDirectory(prefix='topology-', dir=WORK) as directory:
        command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', str(cpus),
                   '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none',
                   '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown', '-nic', 'none']
        if mode == 'headless':
            command += ['-vga', 'none']
        if firmware:
            variables = Path(directory) / 'vars.fd'
            shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
            command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)]
        required = ['[CPU-RUNTIME] BSP GDT TSS IST ACTIVE PASS',
                    '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
                    '[CPU-TOPOLOGY] CPUID BSP APIC ID=', '[CPU-TOPOLOGY] RUNNING CPUS=1',
                    '[CPU-TOPOLOGY] PIC/PIT RETAINED', '[IRQ] PIC READY', '[CLOCK] PIT 100 HZ READY',
                    '[PROC] TIMER PREEMPTION PASS', '[RUNTIME] READY ' + mode.upper(),
                    '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
        if expect_madt:
            required += ['[CPU-RUNTIME] REGISTERED CPUS=' + str(cpus) + '\n',
                         '[CPU-RUNTIME] EXCLUDED CPUS=0\n',
                         '[CPU-RUNTIME] BSP OWNERSHIP READY',
                         '[CPU-TOPOLOGY] MADT READY', '[CPU-TOPOLOGY] BSP VALIDATED',
                         '[CPU-TOPOLOGY] ENABLED CPUS=' + str(cpus) + '\n']
        required.append('[APIC-PROBE] PIC/PIT RETAINED')
        if expect_apic_probe:
            required += ['[APIC-PROBE] CONTROLLER DISCOVERY READY',
                         '[APIC-PROBE] LOCAL APIC ID=', '[APIC-PROBE] IOAPIC ID=',
                         '[APIC-PROBE] ISA IRQ=0 GSI=2 PIN=2',
                         '[APIC-PROBE] ISA IRQ=1 GSI=1 PIN=1',
                         '[APIC-PROBE] ISA IRQ=12 GSI=12 PIN=12']
        with (WORK / (label + '.stderr.log')).open('wb') as stderr:
            process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
            try:
                deadline = time.monotonic() + 60
                while time.monotonic() < deadline:
                    text = serial.read_text(errors='replace')
                    if all(marker in text for marker in required):
                        break
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited early: ' + label)
                    time.sleep(0.2)
                else:
                    raise RuntimeError(label + ' missing: ' + repr([m for m in required if m not in text]) + '; log=' + str(serial))
                assert 'SELF TEST FAILED' not in text
                assert '[CPU] EXCEPTION FAILED' not in text
                assert '[RUNTIME-PROBE] FAIL' not in text
                if mode == 'headless':
                    assert '[FB] READY' not in text
                if expect_madt:
                    discovered = re.search(r'\[CPU-TOPOLOGY\] DISCOVERED CPUS=(\d+)', text)
                    controllers = re.search(r'\[CPU-TOPOLOGY\] IOAPIC COUNT=(\d+)', text)
                    assert discovered and int(discovered.group(1)) >= cpus
                    assert controllers and int(controllers.group(1)) >= 1
                    entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
                    assert len(entries) == cpus, entries
                    assert [int(entry[0]) for entry in entries] == list(range(cpus)), entries
                    assert len({int(entry[1]) for entry in entries}) == cpus, entries
                    assert entries[0][2] == 'BSP ONLINE', entries
                    assert all(entry[2] == 'AP DISCOVERED' for entry in entries[1:]), entries
                    bsp = re.search(r'\[CPU-TOPOLOGY\] CPUID BSP APIC ID=(0x[0-9a-f]+)', text)
                    assert bsp and int(bsp.group(1), 16) == int(entries[0][1]), entries
                    print('[PASS]', label, 'runtime CPU identities and BSP-only ownership', flush=True)
                    print('[PASS]', label, 'MADT enabled CPUs=' + str(cpus), 'running CPUs=1', flush=True)
                else:
                    assert '[CPU-RUNTIME] BSP ONLY FALLBACK' in text
                    assert '[CPU-RUNTIME] AP DISCOVERED' not in text
                    assert not re.search(r'\[CPU-RUNTIME\] LOGICAL ID=\d+ APIC ID=\d+ AP DISCOVERED', text)
                    assert '[CPU-TOPOLOGY] ACPI ROOT UNAVAILABLE' in text
                    assert '[CPU-TOPOLOGY] MADT READY' not in text
                    print('[PASS]', label, 'strict ACPI fallback, running CPUs=1', flush=True)
                if expect_apic_probe:
                    pins = re.search(r'\[APIC-PROBE\] IOAPIC ID=\d+ VERSION=0x[0-9a-f]+ GSI BASE=0 PINS=(\d+)', text)
                    assert pins and int(pins.group(1)) == 24, text
                    assert '[APIC-PROBE] LOCAL APIC ID=0' in text
                    print('[PASS]', label, 'hardware APIC identity, 24 IOAPIC pins, ISA routes; PIC/PIT retained', flush=True)
                elif not expect_madt:
                    assert '[APIC-PROBE] TOPOLOGY UNAVAILABLE' in text
                    assert '[APIC-PROBE] CONTROLLER DISCOVERY READY' not in text
                assert process.poll() is None
            finally:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--cpus', type=int, nargs='+', choices=(1, 2, 4, 8), default=[1, 2, 4, 8])
    parser.add_argument('--expect-madt', action='store_true')
    parser.add_argument('--expect-apic-probe', action='store_true', help='Require validated local APIC and IOAPIC hardware discovery')
    args = parser.parse_args()
    if args.expect_apic_probe and not args.expect_madt:
        parser.error('--expect-apic-probe requires --expect-madt')
    WORK.mkdir(parents=True, exist_ok=True)
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        for cpus in args.cpus:
            run_case(args.qemu, args.firmware.resolve() if args.firmware else None, mode, cpus, args.expect_madt, args.expect_apic_probe)


if __name__ == '__main__':
    main()
