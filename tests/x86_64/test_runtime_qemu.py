"""Bounded QEMU runtime tests. Never attach a host disk or existing VM."""
import argparse
import tempfile
import shutil
import socket
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance'


def run_case(qemu, mode, network, firmware=None, runtime_probe=False, virtio_gpu=False, virtio_net=False, expect_apic=False, expect_apic_fallback=False, hpet_mode=None, clocksource='pit', clockfault=None, clockevent=None, deterministic=False, clockevent_fault=False, netirq=None, expect_netirq_rejected=False, watchdog_fault=False, cpu_count=1):
    name = mode + ('-network' if network else '-nonet') + ('-' + Path(firmware).stem if firmware else '-bios')
    if cpu_count != 1:
        name += '-smp' + str(cpu_count)
    if virtio_gpu:
        name += '-virtio-gpu'
    if network and virtio_net:
        name += '-virtio-net'
    if expect_apic:
        name += '-apic'
    elif expect_apic_fallback:
        name += '-apic-fallback'
    if hpet_mode:
        name += '-hpet-' + hpet_mode
    machine = 'pc,hpet=off' if hpet_mode == 'absent' else 'pc,hpet=on' if hpet_mode == 'ready' else 'pc'
    if clocksource != 'pit':
        name += '-clocksource-' + clocksource
    work = WORK / ('clock-fault-' + clockfault) if clockfault else WORK
    if watchdog_fault:
        work = WORK / 'watchdog-fault'
        name += '-main-context-stall'
    if clockevent_fault:
        work = WORK / 'clock-event-fault'
        name += '-watchdog-fault'
    if clockfault:
        name += '-clockfault-' + clockfault
    if netirq:
        suffix = 'netirq-' + netirq + ('-apic' if expect_apic or expect_apic_fallback else '-pic')
        work = work / suffix
        name += '-' + suffix
    if expect_netirq_rejected:
        name += '-route-rejected'
    if not work.is_dir():
        raise RuntimeError('Missing acceptance directory: ' + str(work))
    if clockevent:
        name += '-clockevent-' + clockevent
    if deterministic:
        name += '-icount'
    serial = work / (name + '.log')
    serial.write_bytes(b'')
    image = work / (mode + '.iso')
    if not image.is_file():
        raise RuntimeError('Missing image: ' + str(image))
    command = [qemu, '-machine', machine, '-cpu', 'max', '-m', '512', '-smp', str(cpu_count), '-cdrom', str(image), '-boot', 'd', '-display', 'none', '-monitor', 'none', '-serial', 'file:' + str(serial), '-no-reboot', '-no-shutdown']
    if deterministic:
        # Separate diagnostic fixture: instruction-count virtual time avoids
        # host wall-clock scheduling delays affecting guest timer delivery.
        command += ['-accel', 'tcg,thread=single', '-icount', 'shift=3,align=off,sleep=off']
    if mode == 'headless':
        command += ['-vga', 'none']
    elif virtio_gpu:
        command += ['-vga', 'none', '-device', 'virtio-vga']
    vars_directory = None
    if firmware:
        firmware = Path(firmware).resolve()
        vars_template = firmware.parent / 'edk2-i386-vars.fd'
        if not firmware.is_file() or not vars_template.is_file():
            raise RuntimeError('Missing EDK2 firmware or variable store template')
        vars_directory = tempfile.TemporaryDirectory(prefix='qemu-vars-', dir=WORK)
        vars_file = Path(vars_directory.name) / 'vars.fd'
        shutil.copyfile(vars_template, vars_file)
        # EDK2 code and variable store together form the 4 MiB flash layout.
        # The installed firmware and variable store must never be modified.
        command += ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                    '-drive', 'if=pflash,format=raw,unit=1,file=' + str(vars_file)]
    port = None
    if network:
        with socket.socket() as listener:
            listener.bind(('127.0.0.1', 0))
            port = listener.getsockname()[1]
        command += ['-netdev', 'user,id=net0,hostfwd=tcp:127.0.0.1:' + str(port) + '-:22', '-device', 'virtio-net-pci-non-transitional,netdev=net0' if virtio_net else 'e1000,netdev=net0']
    else:
        command += ['-nic', 'none']
    process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        required = ['[MEM] READY', '[DEVICE] PCI INVENTORY READY', '[DMA] SELF TEST PASS', '[VIRTQUEUE] SELF TEST PASS', '[CLOCK] PIT 100 HZ READY', '[IRQ] PIC READY', '[CLOCK] SELF TEST PASS', '[PROC] RING3 PASS', '[PROC] TIMER PREEMPTION PASS', '[PROC-SCHED] PRODUCTION FIFO CAPACITY GENERATION AND RETIREMENT PASS', '[USERELF] FILE EXECUTION PASS', '[TTY] BLOCKING READINESS AND TIMEOUT PASS', '[TTY] BLOCKED TERMINATION AND WAIT GENERATION REUSE PASS', '[GUIIPC] RING3 EVENT WAIT AND GENERATION RECLAIM PASS', '[TIMER-WAIT] RING3 DEADLINE CANCELLATION AND RECLAIM PASS', '[TTY] RING3 STREAM AND COPY SAFETY PASS', '[TTY] RING3 FOREIGN ENDPOINT REJECTED PASS', '[TTY] EXIT CLEANUP PASS', '[TTY] FAULT CLEANUP PASS', '[TTY] TERMINATION CLEANUP PASS', '[TTY] RING3 ABI AND LIFECYCLE PASS', '[TTY] SHELL WORKER IDENTITY SELF TEST PASS', '[WORKER] RING3 WAIT COMPLETION CANCELLATION AND RECLAIM PASS', '[CAPABILITY] PROCESS LIFECYCLE SELF TEST PASS', '[SERVICE-ACCESS] UNAUTHORIZED PROCESS REJECTED', '[INIT] SERVICE REGISTRY SEALED', '[RUNTIME] READY ' + mode.upper()]
        if WORK.name in ('scheduler-regression', 'idle-regression', 'deadline-regression', 'idle-one-shot', 'phase56-final'):
            required.append('[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS')
        if WORK in (ROOT / 'build/unified-runtime/startup', ROOT / 'build/unified-runtime/stdio'):
            required.append('[STARTUP-ABI] RING3 ARGUMENT ENVIRONMENT EXIT RECLAIM PASS')
        if WORK == ROOT / 'build/unified-runtime/stdio':
            required.extend((
                '[STDIO] RING3 STREAM WAIT PARTIAL EOF RECLAIM PASS',
                '[STDIO] RING3 FAULT CLEANUP PASS',
                '[STDIO] BLOCKED TERMINATION RECLAIM PASS',
                '[STDIO] REAL TIMEOUT RECLAIM PASS',
            ))
        if WORK.name == 'phase56-final':
            required.extend((
                '[CPU-POWER] CPUID CAPABILITIES DISCOVERED',
                '[CPU-POWER] DISCOVERY ONLY; HLT RETAINED; POWER REGISTER ACCESS DISABLED',
            ))
            if firmware:
                required.extend((
                    '[ACPI-POWER] FADT METADATA VALIDATED',
                    '[ACPI-POWER] DISCOVERY ONLY; AML AND POWER CONTROL DISABLED',
                ))
        if firmware:
            required += ['[BOOT64] Firmware: UEFI IA32' if 'i386-code' in firmware.name else '[BOOT64] Firmware: UEFI x64']
        if network:
            required += ['[LWIP] IPv4 address=']
            if virtio_net:
                required += ['[VIRTIO-NET] MODERN PCI READY', '[VIRTIO-NET] Platform DMA and SplitQueue ACTIVE', ' driver=0x0000000000000002']
            else:
                required += ['[E1000] 82540EM READY', '[E1000] Platform DMA buffers ACTIVE', '[DEVICE] ACTIVE E1000']
        if mode == 'headless':
            required += ['[BOOT64] Mode: HEADLESS', '[GUIIPC] SELF TEST SKIPPED HEADLESS']
        else:
            required += ['[FB] READY', '[INPUT] Interactive scheduling ACTIVE']
            if virtio_gpu:
                required += ['[GPU] VirtIO GPU 2D scanout ACTIVE', ' driver=0x0000000000000003']
        if runtime_probe:
            required += ['[PCI-INVENTORY-PROBE] THREE READ ONLY RESCANS PASS',
                         '[RUNTIME-PROBE] START TWO BACKGROUND PROCESSES',
                         '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
        if expect_apic:
            required += ['[APIC-PROBE] CONTROLLER DISCOVERY READY', '[IRQ] APIC BACKEND ACTIVE', '[IRQ] APIC PIT DELIVERY PASS']
        elif expect_apic_fallback:
            required += ['[IRQ] APIC PREREQUISITES REJECTED; PIC RETAINED']
        else:
            required += ['[IRQ] PIC BACKEND SELECTED']
        if hpet_mode:
            required += ['[HPET] PARSER SELF TEST PASS', '[HPET-PROBE] PIT CLOCK RETAINED']
            if hpet_mode == 'ready':
                required += ['[HPET-PROBE] BASE=0x00000000fed00000',
                             '[HPET-PROBE] BLOCK ID=0x000000008086a201',
                             '[HPET-PROBE] PERIOD FS=10000000',
                             '[HPET-PROBE] TIMER COUNT=3',
                             '[HPET-PROBE] COUNTER WIDTH=64',
                             '[HPET-PROBE] COUNTER DISABLE OBSERVED',
                             '[HPET-PROBE] LEGACY DISABLE OBSERVED',
                             '[HPET-PROBE] READ ONLY DISCOVERY READY']
            elif hpet_mode == 'absent':
                required.append('[HPET-PROBE] TABLE UNAVAILABLE')
            elif hpet_mode == 'acpi-unavailable':
                required.append('[HPET-PROBE] ACPI ROOT UNAVAILABLE')
        required += ['[CLOCK-EVENT] PIT 100 HZ RETAINED', '[CLOCK-SOURCE] MONOTONIC PROGRESS PASS']
        if clocksource == 'hpet':
            required += ['[HPET-PROBE] READ ONLY DISCOVERY READY',
                         '[CLOCK-SOURCE] HPET COUNTER ADVANCE PASS',
                         '[CLOCK-SOURCE] HPET LEGACY REPLACEMENT DISABLED',
                         '[CLOCK-SOURCE] HPET BACKEND ACTIVE',
                         '[CLOCK-SOURCE] HPET SUB TICK RESOLUTION PASS',
                         '[CLOCK-SOURCE] HPET PIT CROSS CHECK PASS']
        else:
            required += ['[CLOCK-SOURCE] PIT BACKEND ACTIVE', '[CLOCK-SOURCE] PIT TIME CONTRACT PASS']
            if clocksource == 'fallback':
                required += ['[CLOCK-SOURCE] HPET PREREQUISITES REJECTED',
                             '[CLOCK-SOURCE] HPET REQUEST REJECTED; PIT RETAINED']
            elif clocksource == 'invalid':
                required.append('[CLOCK-SOURCE] INVALID BOOT REQUEST; PIT RETAINED')
        if clockfault:
            fault_markers = {'stall': '[CLOCK-SOURCE] RUNTIME COUNTER STALLED',
                             'regression': '[CLOCK-SOURCE] RUNTIME COUNTER REGRESSION',
                             'configuration': '[CLOCK-SOURCE] RUNTIME CONFIGURATION CHANGED'}
            fault_marker = fault_markers[clockfault]
            required += ['[CLOCK-FAULT] RUNTIME TEST ARMED',
                         '[CLOCK-FAULT] INJECT ' + clockfault.upper(),
                         fault_marker,
                         '[CLOCK-SOURCE] HPET RUNTIME FAILURE; PIT RETAINED',
                         '[CLOCK-FAULT] TRANSITION CONTINUITY PASS',
                         '[CLOCK-FAULT] CONTINUITY AND RECOVERY PASS']
        if clockevent:
            if clockevent == 'lapic':
                required += ['[CLOCK-EVENT] LAPIC EXCLUSIVE SCHEDULER SOURCE PASS',
                             '[CLOCK-EVENT] LAPIC 100 HZ ACTIVE',
                             '[CLOCK-EVENT] PIT WATCHDOG ROUTE RETAINED']
            else:
                required.append('[APIC-TIMER] PIT CLOCK EVENT RETAINED')
            if clockevent in ('ownership', 'calibrated', 'calibration-rejected', 'lapic'):
                required += ['[APIC-TIMER] EXPLICIT OWNERSHIP ACQUIRED',
                             '[APIC-TIMER] LEGACY COUNTER STOPPED',
                             '[APIC-TIMER] MASKED ONE SHOT BASELINE READY',
                             '[APIC-TIMER] LVT=0x00010040',
                             '[APIC-TIMER] INITIAL COUNT=0x00000000',
                             '[APIC-TIMER] CURRENT COUNT=0x00000000',
                             '[APIC-TIMER] MASKED STOPPED STATE VERIFIED',
                             '[APIC-TIMER] READ ONLY DISCOVERY READY']
                if clockevent in ('calibrated', 'lapic'):
                    required += ['[APIC-TIMER] CALIBRATION MASKED STOP PASS',
                                 '[APIC-TIMER] HPET CALIBRATION PASS',
                                 '[APIC-TIMER] PERIODIC PROBE SAFE STOP PASS',
                                 '[APIC-TIMER] SINGLE SCHEDULER SOURCE PASS',
                                 '[APIC-TIMER] PERIODIC DELIVERY AND EOI PASS']
                elif clockevent == 'calibration-rejected':
                    required.append('[APIC-TIMER] CALIBRATION REJECTED')
            elif clockevent == 'legacy-retained':
                required.append('[APIC-TIMER] EXISTING STATE REJECTED')
            elif clockevent == 'unavailable':
                required.append('[APIC-TIMER] CONTROLLER UNAVAILABLE')
            elif clockevent == 'invalid':
                required.append('[APIC-TIMER] INVALID BOOT REQUEST')
            elif clockevent in ('unsupported', 'reference-required'):
                required.append('[APIC-TIMER] HPET REFERENCE REQUIRED')
        if clockevent_fault:
            required += ['[CLOCK-EVENT-FAULT] TEST ARMED',
                         '[CLOCK-EVENT-FAULT] LAPIC RING3 PREEMPTION PASS',
                         '[CLOCK-EVENT-FAULT] INJECT LAPIC STOP',
                         '[CLOCK-EVENT] LAPIC WATCHDOG STALL; PIT RESTORED',
                         '[CLOCK-EVENT-FAULT] PIT RING3 PREEMPTION PASS',
                         '[CLOCK-EVENT-FAULT] WATCHDOG RECOVERY AND REAP PASS']
        if network and not virtio_net:
            if netirq == 'intx':
                if expect_netirq_rejected:
                    required += ['[DEVICE-IRQ] ROUTE',
                                 '[DEVICE-IRQ] FIRMWARE LEVEL ROUTE UNAVAILABLE',
                                 '[E1000-IRQ] ROUTE REJECTED; POLLING RETAINED']
                elif expect_apic:
                    required += ['[DEVICE-IRQ] APIC PCI ROUTE UNSUPPORTED',
                                 '[E1000-IRQ] ROUTE REJECTED; POLLING RETAINED']
                else:
                    required += ['[E1000-IRQ] INTX RX ACTIVE',
                                 '[E1000-IRQ] HARDWARE RX DELIVERY PASS',
                                 '[E1000-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS']
            elif netirq in ('invalid', 'conflict'):
                required.append('[E1000-IRQ] INVALID MODE; POLLING RETAINED')
        if network and virtio_net:
            if netirq == 'msix':
                if expect_apic:
                    required += ['[VIRTIO-NET-IRQ] MSIX RX ACTIVE',
                                 '[VIRTIO-NET-IRQ] HARDWARE RX DELIVERY PASS',
                                 '[VIRTIO-NET-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS']
                else:
                    required += ['[VIRTIO-NET-IRQ] MSIX PREPARATION REJECTED',
                                 '[VIRTIO-NET-IRQ] POLLING RETAINED']
            elif netirq == 'intx':
                if expect_netirq_rejected:
                    required += ['[DEVICE-IRQ] FIRMWARE LEVEL ROUTE UNAVAILABLE',
                                 '[VIRTIO-NET-IRQ] ROUTE REJECTED; POLLING RETAINED']
                elif expect_apic:
                    required += ['[DEVICE-IRQ] APIC PCI ROUTE UNSUPPORTED',
                                 '[VIRTIO-NET-IRQ] ROUTE REJECTED; POLLING RETAINED']
                else:
                    required += ['[VIRTIO-NET-IRQ] INTX RX ACTIVE',
                                 '[VIRTIO-NET-IRQ] HARDWARE RX DELIVERY PASS',
                                 '[VIRTIO-NET-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS']
            elif netirq in ('invalid', 'conflict'):
                required.append('[VIRTIO-NET-IRQ] INVALID MODE; POLLING RETAINED')
        if watchdog_fault:
            required += ['[WATCHDOG-FAULT] WITHHOLD MAIN CONTEXT CHECKPOINT',
                         '[WATCHDOG-FAULT] REAL PIT STALL DETECTED',
                         '[WATCHDOG-FAULT] RECOVERY AND COUNTERS PASS',
                         '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
        if WORK.name in ('idle-regression', 'one-shot-regression', 'deadline-regression', 'idle-one-shot', 'irq-affinity', 'phase56-final'):
            required.append('[IDLE] entries=')
        if WORK.name in ('one-shot-regression', 'idle-one-shot'):
            required.append('[APIC-ONE-SHOT] FOUR EVENTS REARM CANCEL AND PIT OWNERSHIP PASS')
        if WORK.name in ('deadline-regression', 'idle-one-shot', 'irq-affinity', 'phase56-final'):
            required.append('[WAKE-PLAN] samples=')
        if WORK.name == 'idle-one-shot':
            required += ('[IDLE-ONE-SHOT-FIXTURE] AUTHORIZED PIT RETAINED',
                         '[IDLE-ONE-SHOT] armed=')
        if WORK.name == 'irq-affinity':
            required += ('[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED',
                         '[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS',
                         '[IDLE] entries=', '[WAKE-PLAN] samples=')
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            text = serial.read_text(errors='replace')
            if all(marker in text for marker in required):
                break
            if process.poll() is not None:
                raise RuntimeError('QEMU exited early: ' + str(process.returncode))
            time.sleep(0.2)
        else:
            raise RuntimeError(name + ' missing: ' + repr([m for m in required if m not in text]) + '; log=' + str(serial))
        # Extended host-time observation for the isolated runtime event fixture.
        # Preserve the existing observation interval for every other regression.
        time.sleep(60 if WORK.name == 'idle-one-shot' else 3)
        text = serial.read_text(errors='replace')
        for marker in ('[CPU] EXCEPTION FAILED', '[PROC] ASSERT FAILED', 'SELF TEST FAILED'):
            assert marker not in text, name + ': ' + marker
        if mode == 'headless':
            assert '[FB] READY' not in text
            assert '[GUI] Wallpaper cache' not in text
        if network:
            if virtio_net:
                assert '[E1000] 82540EM READY' not in text, 'Unexpected E1000 fallback'
            # QEMU can accept a forwarded TCP connection even without a guest
            # listener. Require absence of an SSH identification banner.
            with socket.socket() as client:
                client.settimeout(3)
                try:
                    client.connect(('127.0.0.1', port))
                    client.sendall(b'SSH-2.0-YuanxiangOSAcceptance\r\n')
                    data = client.recv(256)
                    assert b'SSH-' not in data, 'Unprovisioned SSH responded'
                except (ConnectionRefusedError, ConnectionResetError, ConnectionAbortedError, TimeoutError):
                    pass
        for marker in ('[IRQ] APIC ROLLBACK FAILED', '[IRQ] APIC SOURCE ENABLE FAILED', '[IRQ] APIC PIT DELIVERY FAILED', '[IRQ] APIC ROUTE UPDATE FAILED', '[IRQ] APIC ISR READ FAILED', '[IRQ] UNEXPECTED APIC VECTOR', '[IRQ] PIC MASK LOST'):
            assert marker not in text, name + ': ' + marker
        if expect_apic:
            assert '[IRQ] APIC CONFIGURATION REJECTED' not in text
            assert '[IRQ] APIC PREREQUISITES REJECTED' not in text
        else:
            assert '[IRQ] APIC BACKEND ACTIVE' not in text
        if hpet_mode:
            for marker in ('[HPET] PARSER SELF TEST FAILED', '[HPET-PROBE] TABLE REJECTED',
                           '[HPET-PROBE] DUPLICATE TABLE REJECTED', '[HPET-PROBE] MMIO REJECTED',
                           '[HPET-PROBE] CAPABILITIES REJECTED'):
                assert marker not in text, name + ': ' + marker
            assert all(marker in text for marker in required), name + ': required marker lost'
            if hpet_mode == 'ready':
                assert '[HPET-PROBE] TABLE UNAVAILABLE' not in text
                assert '[HPET-PROBE] ACPI ROOT UNAVAILABLE' not in text
            else:
                for marker in ('[HPET-PROBE] READ ONLY DISCOVERY READY', '[HPET-PROBE] BASE=',
                               '[HPET-PROBE] BLOCK ID=', '[HPET-PROBE] PERIOD FS=',
                               '[HPET-PROBE] COUNTER WIDTH='):
                    assert marker not in text, name + ': unexpected HPET hardware discovery'
        for marker in ('[CLOCK-SOURCE] HPET ROLLBACK FAILED',
                       '[CLOCK-SOURCE] CROSS CHECK FAILED',
                       '[CLOCK-SOURCE] HPET COUNTER REGRESSION',
                       '[CLOCK-SOURCE] HPET ENABLE REJECTED',
                       '[CLOCK-SOURCE] HPET COUNTER VALIDATION REJECTED'):
            assert marker not in text, name + ': ' + marker
        if clocksource == 'hpet':
            assert '[CLOCK-SOURCE] PIT BACKEND ACTIVE' not in text
            assert '[CLOCK-SOURCE] HPET REQUEST REJECTED' not in text
            assert '[CLOCK-SOURCE] INVALID BOOT REQUEST' not in text
        else:
            assert '[CLOCK-SOURCE] HPET BACKEND ACTIVE' not in text
            assert '[CLOCK-SOURCE] HPET COUNTER ADVANCE PASS' not in text
            if clocksource == 'pit':
                assert '[CLOCK-SOURCE] INVALID BOOT REQUEST' not in text
                assert '[CLOCK-SOURCE] HPET REQUEST REJECTED' not in text
        assert '[CLOCK-FAULT] TEST FAILED' not in text, name + ': clock fault fixture failed'
        if clockfault:
            sequence = ['[CLOCK-SOURCE] HPET PIT CROSS CHECK PASS',
                        '[RUNTIME] READY ' + mode.upper(),
                        '[CLOCK-FAULT] RUNTIME TEST ARMED',
                        '[CLOCK-FAULT] INJECT ' + clockfault.upper(),
                        fault_marker,
                        '[CLOCK-SOURCE] HPET RUNTIME FAILURE; PIT RETAINED',
                        '[CLOCK-FAULT] TRANSITION CONTINUITY PASS',
                        '[CLOCK-FAULT] CONTINUITY AND RECOVERY PASS']
            position = -1
            for marker in sequence:
                assert text.count(marker) == 1, name + ': missing or duplicate ' + marker
                current_position = text.index(marker)
                assert current_position > position, name + ': invalid fault event order'
                position = current_position
            for fault, marker in fault_markers.items():
                if fault != clockfault:
                    assert marker not in text, name + ': unexpected fault branch'
                    assert '[CLOCK-FAULT] INJECT ' + fault.upper() not in text
        else:
            assert '[CLOCK-SOURCE] HPET RUNTIME FAILURE' not in text, name + ': unexpected runtime fallback'
            assert '[CLOCK-FAULT]' not in text, name + ': unexpected fault fixture execution'
        for marker in ('[APIC-TIMER] SAFE STOP FAILED',
                       '[APIC-TIMER] UNEXPECTED PENDING VECTOR',
                       '[APIC-TIMER] TAKEOVER REJECTED',
                       '[APIC-TIMER] OWNERSHIP REQUEST REJECTED',
                       '[APIC-TIMER] REGISTER READ REJECTED'):
            assert marker not in text, name + ': ' + marker
        if clockevent in ('ownership', 'calibrated', 'calibration-rejected', 'lapic'):
            sequence = ['[IRQ] APIC PIT DELIVERY PASS',
                        '[CLOCK-SOURCE] HPET PIT CROSS CHECK PASS',
                        '[APIC-TIMER] EXPLICIT OWNERSHIP ACQUIRED',
                        '[APIC-TIMER] LEGACY COUNTER STOPPED',
                        '[APIC-TIMER] MASKED ONE SHOT BASELINE READY',
                        '[APIC-TIMER] MASKED STOPPED STATE VERIFIED',
                        '[APIC-TIMER] READ ONLY DISCOVERY READY',
                        '[RUNTIME] READY ' + mode.upper()]
            position = -1
            for marker in sequence:
                assert text.count(marker) == 1, name + ': missing or duplicate ' + marker
                current_position = text.index(marker)
                assert current_position > position, name + ': invalid ownership event order'
                position = current_position
            if clockevent in ('calibrated', 'lapic'):
                calibration_sequence = ['[APIC-TIMER] CALIBRATION DIVISOR=0x00000010',
                                        '[APIC-TIMER] CALIBRATION ELAPSED NS=',
                                        '[APIC-TIMER] CALIBRATION ELAPSED COUNTS=',
                                        '[APIC-TIMER] PERIODIC INITIAL COUNT=',
                                        '[APIC-TIMER] CALIBRATION MASKED STOP PASS',
                                        '[APIC-TIMER] HPET CALIBRATION PASS',
                                        ('[CLOCK-EVENT] LAPIC 100 HZ ACTIVE' if clockevent == 'lapic' else '[APIC-TIMER] PIT CLOCK EVENT RETAINED')]
                position = text.index('[APIC-TIMER] READ ONLY DISCOVERY READY')
                for marker in calibration_sequence:
                    assert text.count(marker) == 1, name + ': missing or duplicate ' + marker
                    current_position = text.index(marker)
                    assert current_position > position, name + ': invalid calibration event order'
                    position = current_position
                assert position < text.index('[RUNTIME] READY ' + mode.upper())
                def hex_value(marker):
                    return int(text.split(marker, 1)[1].splitlines()[0].strip(), 16)
                elapsed_ns = hex_value('[APIC-TIMER] CALIBRATION ELAPSED NS=')
                counts = hex_value('[APIC-TIMER] CALIBRATION ELAPSED COUNTS=')
                periodic = hex_value('[APIC-TIMER] PERIODIC INITIAL COUNT=')
                assert 100000000 <= elapsed_ns <= 200000000
                assert 0 < counts < 0xffffffff
                assert 0 < periodic <= 0xffffffff
                denominator = elapsed_ns * 100
                assert periodic == (counts * 1000000000 + denominator // 2) // denominator
                probe_ns = hex_value('[APIC-TIMER] PROBE ELAPSED NS=')
                lapic_events = hex_value('[APIC-TIMER] PROBE LAPIC EVENTS=')
                pit_events = hex_value('[APIC-TIMER] PROBE PIT EVENTS=')
                scheduler_ticks = hex_value('[APIC-TIMER] PROBE SCHEDULER TICKS=')
                assert 300000000 <= probe_ns <= 600000000
                expected_events = probe_ns // 10000000
                assert abs(lapic_events - expected_events) <= 3
                assert abs(pit_events - expected_events) <= 3
                assert scheduler_ticks == pit_events
                assert '[APIC-TIMER] PERIODIC PROBE REJECTED' not in text
                assert '[APIC-TIMER] ISR READ FAILED' not in text
                assert text.index('[APIC-TIMER] HPET CALIBRATION PASS') < text.index('[APIC-TIMER] PERIODIC DELIVERY AND EOI PASS') < text.index('[RUNTIME] READY ' + mode.upper())
                print('[PERIODIC]', name, 'elapsed_ns=', probe_ns, 'lapic=', lapic_events, 'pit=', pit_events, 'scheduler=', scheduler_ticks, flush=True)
                if clockevent == 'lapic':
                    switch_ns = hex_value('[CLOCK-EVENT] SWITCH ELAPSED NS=')
                    switch_lapic = hex_value('[CLOCK-EVENT] SWITCH LAPIC EVENTS=')
                    switch_pit = hex_value('[CLOCK-EVENT] SWITCH PIT EVENTS=')
                    switch_ticks = hex_value('[CLOCK-EVENT] SWITCH SCHEDULER TICKS=')
                    assert 300000000 <= switch_ns <= 600000000
                    expected = switch_ns // 10000000
                    assert abs(switch_lapic - expected) <= 3
                    assert abs(switch_pit - expected) <= 3
                    assert switch_ticks == switch_lapic
                    assert '[APIC-TIMER] PIT CLOCK EVENT RETAINED' not in text
                    assert '[CLOCK-EVENT] LAPIC ACTIVATION REJECTED' not in text
                    if not clockevent_fault:
                        assert '[CLOCK-EVENT] LAPIC WATCHDOG STALL' not in text
                    assert text.count('[CLOCK-EVENT] LAPIC 100 HZ ACTIVE') == 1
                    assert text.index('[APIC-TIMER] PERIODIC DELIVERY AND EOI PASS') < text.index('[CLOCK-EVENT] LAPIC EXCLUSIVE SCHEDULER SOURCE PASS') < text.index('[RUNTIME] READY ' + mode.upper())
                    print('[SWITCH]', name, 'elapsed_ns=', switch_ns, 'lapic=', switch_lapic, 'pit=', switch_pit, 'scheduler=', switch_ticks, flush=True)
                assert '[APIC-TIMER] CALIBRATION REJECTED' not in text
                print('[CALIBRATION]', name, 'elapsed_ns=', elapsed_ns, 'counts=', counts, 'initial_count=', periodic, flush=True)
            elif clockevent == 'calibration-rejected':
                assert '[APIC-TIMER] HPET CALIBRATION PASS' not in text
            assert '[APIC-TIMER] EXISTING STATE REJECTED' not in text
        else:
            assert '[APIC-TIMER] EXPLICIT OWNERSHIP ACQUIRED' not in text
            assert '[APIC-TIMER] LEGACY COUNTER STOPPED' not in text
        assert '[CLOCK-EVENT-FAULT] TEST FAILED' not in text
        if clockevent_fault:
            sequence = ['[CLOCK-EVENT] LAPIC 100 HZ ACTIVE',
                        '[RUNTIME] READY ' + mode.upper(),
                        '[CLOCK-EVENT-FAULT] TEST ARMED',
                        '[CLOCK-EVENT-FAULT] LAPIC RING3 PREEMPTION PASS',
                        '[CLOCK-EVENT-FAULT] INJECT LAPIC STOP',
                        '[CLOCK-EVENT] LAPIC WATCHDOG STALL; PIT RESTORED',
                        '[CLOCK-EVENT-FAULT] PIT RING3 PREEMPTION PASS',
                        '[CLOCK-EVENT-FAULT] WATCHDOG RECOVERY AND REAP PASS',
                        '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
            position = -1
            for marker in sequence:
                assert text.count(marker) == 1, name + ': missing or duplicate ' + marker
                current_position = text.index(marker)
                assert current_position > position, name + ': invalid watchdog recovery order'
                position = current_position
            def fault_value(key):
                return int(text.split('[CLOCK-EVENT-FAULT] ' + key + '=', 1)[1].splitlines()[0].strip(), 16)
            pit_events = fault_value('PIT EVENTS')
            lapic_events = fault_value('LAPIC EVENTS')
            scheduler_ticks = fault_value('SCHEDULER TICKS')
            assert lapic_events == 0
            assert pit_events >= 10
            assert 0 < scheduler_ticks <= pit_events
            print('[WATCHDOG]', name, 'pit=', pit_events, 'lapic=', lapic_events, 'scheduler=', scheduler_ticks, flush=True)
        else:
            assert '[CLOCK-EVENT-FAULT]' not in text, name + ': unexpected fault fixture'
        assert '[BLOCK-PROBE] START' not in text, name + ': unexpected block diagnostics'
        assert '[BLOCK-PROBE] FAIL' not in text, name + ': block diagnostics failed'
        assert '[VIRTIO-BLK] MODERN PCI READY' not in text, name + ': unexpected block device'
        assert '[PCI-INVENTORY-PROBE] FAIL' not in text, name + ': PCI inventory probe failed'
        inventory_pass = '[PCI-INVENTORY-PROBE] THREE READ ONLY RESCANS PASS'
        assert text.count(inventory_pass) == (1 if runtime_probe else 0), name
        if runtime_probe:
            assert text.index(inventory_pass) < text.index('[RUNTIME-PROBE] START TWO BACKGROUND PROCESSES'), name
        assert '[RUNTIME-PROBE] FAIL' not in text, name + ': runtime probe failed'
        if not runtime_probe:
            assert '[RUNTIME-PROBE] START' not in text, 'Unexpected diagnostic task startup'
        text = serial.read_text(errors='replace')
        if network and not virtio_net and netirq == 'intx' and not expect_apic and not expect_netirq_rejected:
            sequence = ['[IRQ] PIC BACKEND SELECTED',
                        '[E1000-IRQ] INTX RX ACTIVE',
                        '[E1000-IRQ] HARDWARE RX DELIVERY PASS',
                        '[E1000-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS']
            position = -1
            for marker in sequence:
                assert text.count(marker) == 1, name + ': missing or duplicate ' + marker
                current = text.index(marker)
                assert current > position, name + ': incorrect network IRQ event order'
                position = current
            assert '[E1000-IRQ] ROUTE REJECTED' not in text
            assert '[E1000-IRQ] POLLING FALLBACK' not in text
        else:
            for marker in ('[E1000-IRQ] INTX RX ACTIVE',
                           '[E1000-IRQ] HARDWARE RX DELIVERY PASS',
                           '[E1000-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS'):
                assert marker not in text, name + ': unexpected network IRQ activation'
        if network and not virtio_net and expect_netirq_rejected:
            import re
            route = re.search(r'\[DEVICE-IRQ\] ROUTE bus=0x([0-9a-f]+) slot=0x([0-9a-f]+) function=0x([0-9a-f]+) line=0x([0-9a-f]+) pin=0x([0-9a-f]+) ELCR0=0x([0-9a-f]+) ELCR1=0x([0-9a-f]+)', text)
            assert route, name + ': missing PCI route diagnostics'
            bus, slot, function, line, pin, elcr0, elcr1 = (int(value, 16) for value in route.groups())
            # QEMU PCI slot allocation differs when the VGA device is absent.
            # Correlate the rejected route with the discovered E1000 identity
            # rather than hardcoding a desktop-only PCI address.
            discovered = re.findall(r'\[HW\] PCI network vendor=0x([0-9a-fA-F]+) device=0x([0-9a-fA-F]+) subclass=0x([0-9a-fA-F]+) bus=0x([0-9a-fA-F]+) slot=0x([0-9a-fA-F]+) function=0x([0-9a-fA-F]+)', text)
            e1000_devices = [tuple(int(value, 16) for value in item[3:])
                             for item in discovered
                             if tuple(int(value, 16) for value in item[:3]) == (0x8086, 0x100e, 0)]
            assert len(e1000_devices) == 1, (name, e1000_devices)
            assert (bus, slot, function) == e1000_devices[0], (name, route.groups(), e1000_devices)
            assert line in (3, 4, 5, 6, 7, 9, 10, 11), (name, line)
            assert 1 <= pin <= 4, (name, pin)
            elcr = elcr0 if line < 8 else elcr1
            assert not (elcr & (1 << (line & 7))), 'Unexpected firmware level-triggered route'
            assert text.count('[DEVICE-IRQ] FIRMWARE LEVEL ROUTE UNAVAILABLE') == 1
            assert text.count('[E1000-IRQ] ROUTE REJECTED; POLLING RETAINED') == 1
            assert text.index('[DEVICE-IRQ] FIRMWARE LEVEL ROUTE UNAVAILABLE') < text.index('[E1000-IRQ] ROUTE REJECTED; POLLING RETAINED')
            assert '[DEVICE-IRQ] PIC LEVEL ROUTE VALIDATED' not in text
            assert '[E1000-IRQ] POLLING FALLBACK' not in text
            assert '[LWIP] IPv4 address=10.0.2.15' in text
            print('[NETIRQ-REJECTED]', name, 'line=', line, 'pin=', pin, 'elcr0=', hex(elcr0), 'elcr1=', hex(elcr1), flush=True)
        virtio_irq_sequence = ['[VIRTIO-NET-IRQ] ' + ('MSIX' if netirq == 'msix' else 'INTX') + ' RX ACTIVE',
                               '[VIRTIO-NET-IRQ] HARDWARE RX DELIVERY PASS',
                               '[VIRTIO-NET-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS']
        if network and virtio_net and not expect_netirq_rejected and ((netirq == 'intx' and not expect_apic) or (netirq == 'msix' and expect_apic)):
            position = -1
            for marker in virtio_irq_sequence:
                assert text.count(marker) == 1, (name, marker)
                current = text.index(marker)
                assert current > position, (name, marker)
                position = current
            assert '[VIRTIO-NET-IRQ] ROUTE REJECTED' not in text
            assert '[VIRTIO-NET-IRQ] POLLING FALLBACK' not in text
            assert '[VIRTIO-NET-IRQ] INTERRUPT DISABLE FAILED' not in text
        else:
            for marker in virtio_irq_sequence:
                assert marker not in text, (name, marker)
        if network and virtio_net and netirq == 'msix' and expect_apic:
            import re
            vector = re.search(r'\[VIRTIO-NET-IRQ\] msix_vector=0x([0-9a-f]+)', text)
            assert vector and 0x50 <= int(vector.group(1), 16) <= 0x5f, name
            assert '[VIRTIO-NET-IRQ] INTX RX ACTIVE' not in text
            assert '[VIRTIO-NET-IRQ] MSIX PREPARATION REJECTED' not in text
            assert '[VIRTIO-NET-IRQ] MSIX QUEUE ROUTING REJECTED' not in text
            assert '[VIRTIO-NET-IRQ] MSIX ENABLE FAILED' not in text
            assert '[VIRTIO-NET-IRQ] RX WATCHDOG MISS LIMIT REACHED' not in text
            assert '[VIRTIO-NET] FAILED AND DMA RELEASED' not in text
            assert '[VIRTIO-NET] DMA resources quarantined' not in text
            assert '[LWIP] IPv4 address=10.0.2.15' in text
            print('[MSIX]', name, 'vector=', hex(int(vector.group(1), 16)), flush=True)
        else:
            assert '[VIRTIO-NET-IRQ] MSIX RX ACTIVE' not in text
        if network and virtio_net and expect_netirq_rejected:
            import re
            route = re.search(r'\[DEVICE-IRQ\] ROUTE bus=0x([0-9a-f]+) slot=0x([0-9a-f]+) function=0x([0-9a-f]+) line=0x([0-9a-f]+) pin=0x([0-9a-f]+) ELCR0=0x([0-9a-f]+) ELCR1=0x([0-9a-f]+)', text)
            assert route, name + ': missing VirtIO PCI route diagnostics'
            bus, slot, function, line, pin, elcr0, elcr1 = (int(value, 16) for value in route.groups())
            discovered = re.findall(r'\[HW\] PCI network vendor=0x([0-9a-fA-F]+) device=0x([0-9a-fA-F]+) subclass=0x([0-9a-fA-F]+) bus=0x([0-9a-fA-F]+) slot=0x([0-9a-fA-F]+) function=0x([0-9a-fA-F]+)', text)
            identities = [tuple(int(value, 16) for value in item[3:]) for item in discovered
                          if tuple(int(value, 16) for value in item[:3]) == (0x1af4, 0x1041, 0)]
            assert len(identities) == 1 and identities[0] == (bus, slot, function), (name, identities, route.groups())
            assert line in (3, 4, 5, 6, 7, 9, 10, 11) and 1 <= pin <= 4
            elcr = elcr0 if line < 8 else elcr1
            assert not (elcr & (1 << (line & 7)))
            assert text.count('[VIRTIO-NET-IRQ] ROUTE REJECTED; POLLING RETAINED') == 1
            assert '[VIRTIO-NET-IRQ] POLLING FALLBACK' not in text
            assert '[LWIP] IPv4 address=10.0.2.15' in text
        if WORK.name in ('scheduler-regression', 'idle-regression', 'deadline-regression', 'idle-one-shot', 'phase56-final'):
            fpu_marker = '[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS'
            assert text.count(fpu_marker) == 1, name + ': missing or duplicate process FPU acceptance'
            assert text.index(fpu_marker) < text.index('[PROC] RING3 PASS'), name + ': invalid FPU acceptance order'
        if WORK.name in ('one-shot-regression', 'idle-one-shot'):
            marker = '[APIC-ONE-SHOT] FOUR EVENTS REARM CANCEL AND PIT OWNERSHIP PASS'
            assert text.count(marker) == 1, name
            assert '[APIC-ONE-SHOT] DELIVERY OR CANCELLATION FAILED' not in text, name
            assert text.index('[APIC-TIMER] PERIODIC DELIVERY AND EOI PASS') < text.index(marker) < text.index('[RUNTIME] READY ' + mode.upper()), name
            assert '[CLOCK-EVENT] LAPIC 100 HZ ACTIVE' not in text, name
            print('[ONE-SHOT-PASS]', name, 'PIT scheduler retained; four events and cancellation verified', flush=True)
        if WORK.name in ('idle-regression', 'one-shot-regression', 'deadline-regression', 'idle-one-shot', 'irq-affinity', 'phase56-final'):
            import re
            reports = re.findall(r'\[IDLE\] entries=(\d+) returns=(\d+) elapsed_ns=(\d+) idle_ns=(\d+) max_idle_ns=(\d+) invalid=(\d+) deferred=(\d+)\r?\n', text)
            assert len(reports) == 1, (name, 'Missing or duplicate complete idle report', reports)
            entries, returns, elapsed, idle, maximum, invalid, deferred = map(int, reports[0])
            assert entries > 0 and entries == returns, (name, entries, returns)
            assert elapsed >= 1000000000, (name, elapsed)
            assert 0 < maximum <= idle <= elapsed, (name, maximum, idle, elapsed)
            assert invalid == 0, (name, 'Invalid idle samples', invalid)
            assert text.index('[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP') < text.index('[IDLE] entries='), name
            print('[IDLE-PASS]', name, 'entries=', entries, 'returns=', returns,
                  'elapsed_ns=', elapsed, 'idle_ns=', idle, 'max_idle_ns=', maximum,
                  'idle_percent=', round(100.0 * idle / elapsed, 2),
                  'invalid=', invalid, 'deferred=', deferred, flush=True)
        if WORK.name in ('deadline-regression', 'idle-one-shot', 'irq-affinity', 'phase56-final'):
            import re
            reports = re.findall(r'\[WAKE-PLAN\] samples=(\d+) immediate=(\d+) incomplete=(\d+) min_ns=(\d+) max_ns=(\d+) limiting_mask=(\d+)\r?\n', text)
            assert len(reports) == 1, (name, reports)
            samples, immediate, incomplete, minimum, maximum, mask = map(int, reports[0])
            assert samples >= entries > 0, (name, samples, entries)
            assert 0 <= immediate <= samples and incomplete == 0, (name, immediate, incomplete)
            assert 0 <= minimum <= maximum <= 10000000, (name, minimum, maximum)
            assert 0 < mask < (1 << 9), (name, mask)
            assert text.index('[IDLE] entries=') < text.index('[WAKE-PLAN] samples='), name
            print('[WAKE-PLAN-PASS]', name, 'samples=', samples, 'immediate=', immediate,
                  'incomplete=', incomplete, 'min_ns=', minimum, 'max_ns=', maximum,
                  'limiting_mask=', hex(mask), flush=True)
        if WORK.name == 'idle-one-shot':
            import re
            authorized = '[IDLE-ONE-SHOT-FIXTURE] AUTHORIZED PIT RETAINED'
            assert text.count(authorized) == 1, name
            assert '[IDLE-ONE-SHOT-FIXTURE] AUTHORIZATION REJECTED' not in text, name
            assert '[CLOCK-EVENT] LAPIC 100 HZ ACTIVE' not in text, name
            reports = re.findall(r'\[IDLE-ONE-SHOT\] armed=(\d+) delivered=(\d+) interrupted=(\d+) rejected=(\d+) invalid=(\d+) periodic=(\d+) disabled=(\d+)\r?\n', text)
            assert len(reports) == 1, (name, reports)
            armed, delivered, interrupted, rejected, invalid, periodic, disabled = map(int, reports[0])
            print('[IDLE-ONE-SHOT-OBSERVED]', name, 'armed=', armed, 'delivered=', delivered,
                  'interrupted=', interrupted, 'rejected=', rejected, 'invalid=', invalid,
                  'periodic=', periodic, 'disabled=', disabled, flush=True)
            assert armed > 0 and delivered > 0, (name, 'No real runtime one-shot delivery')
            assert interrupted > 0, (name, 'No early IRQ cancellation observed')
            assert invalid == disabled == 0, (name, 'Invalid runtime lifecycle')
            assert armed == delivered + interrupted, (name, 'Unbalanced one-shot lifecycle')
            assert armed + periodic == entries, (name, 'Idle entry accounting mismatch')
            assert rejected <= periodic, (name, 'Rejection accounting mismatch')
            assert text.index(authorized) < text.index('[IDLE] entries=') < text.index('[IDLE-ONE-SHOT] armed='), name
            for marker in ('[APIC-TIMER] SAFE STOP FAILED', '[APIC-TIMER] ISR READ FAILED',
                           '[CLOCK-SOURCE] HPET RUNTIME FAILURE', '[WATCHDOG] STALL',
                           '[IDLE-ONE-SHOT-FIXTURE] AUTHORIZATION REJECTED'):
                assert marker not in text, (name, marker)
            print('[IDLE-ONE-SHOT-PASS]', name, '60s host-time observation completed', flush=True)
        if WORK.name == 'irq-affinity':
            marker = '[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED'
            assert text.count(marker) == 1, name
            assert text.index(marker) < text.index('[IRQ] APIC BACKEND ACTIVE') < text.index('[IRQ] APIC PIT DELIVERY PASS'), name
            for failure in ('[IRQ-AFFINITY] BSP ROUTE READBACK FAILED',
                            '[IRQ-AFFINITY] UNAUTHORIZED TARGET ACCEPTED',
                            '[IDLE-ONE-SHOT-FIXTURE]', '[SMP-SYNC-FIXTURE]'):
                assert failure not in text, (name, failure)
            assert '[CPU-TOPOLOGY] RUNNING CPUS=1' in text, name
            assert '[CPU-RUNTIME] REGISTERED CPUS=' + str(cpu_count) + '\n' in text, name
            assert '[CPU-TOPOLOGY] ENABLED CPUS=' + str(cpu_count) + '\n' in text, name
            assert text.count(' AP DISCOVERED') == cpu_count - 1, name
            assert text.count(' BSP ONLINE') == 1, name
            assert '[CPU-STARTUP] PARKED APS=' not in text, name
            print('[IRQ-AFFINITY-PASS]', name, 'BSP route readback and AP rejection', flush=True)
        if WORK.name == 'phase56-final':
            assert text.count('[CPU-POWER] CPUID CAPABILITIES DISCOVERED') == 1, name
            if firmware:
                assert text.count('[ACPI-POWER] FADT METADATA VALIDATED') == 1, name
            for marker in ('[STORAGE-IRQ-FIXTURE]', '[STORAGE-WAIT-FIXTURE]',
                           '[IDLE-ONE-SHOT-FIXTURE]', '[SMP-SYNC-FIXTURE]'):
                assert marker not in text, (name, marker)
            print('[POWER-DISCOVERY-PASS]', name, 'read-only discovery; conservative idle retained', flush=True)
        assert process.poll() is None, name + ': guest exited'
        print('[PASS]', name, flush=True)
    finally:
        if process.poll() is None:
            process.terminate()
        try:
            _, stderr = process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            _, stderr = process.communicate(timeout=5)
        (work / (name + '.stderr.log')).write_bytes(stderr or b'')
        if vars_directory is not None:
            vars_directory.cleanup()


def main():
    global WORK
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', default=shutil.which('qemu-system-x86_64') or shutil.which('qemu-system-x86_64.exe'))
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--cpu-count', type=int, choices=(1, 2, 4, 8), default=1,
                        help='Additional discovered CPUs for BSP-only IRQ affinity acceptance')
    parser.add_argument('--irq-affinity-regression', action='store_true',
                        help='Require actual BSP IOAPIC route readback and AP destination rejection')
    parser.add_argument('--idle-one-shot-regression', action='store_true',
                        help='Require real runtime idle LAPIC one-shot delivery with PIT retained')
    parser.add_argument('--one-shot-regression', action='store_true',
                        help='Require independent LAPIC one-shot delivery with PIT scheduler ownership')
    parser.add_argument('--deadline-regression', action='store_true',
                        help='Require real runtime service wake deadline observations')
    parser.add_argument('--phase56-final', action='store_true', help='Require final Phase 5.6 production configuration and power discovery regression')
    parser.add_argument('--idle-regression', action='store_true',
                        help='Require measured periodic idle entry and return in independent images')
    parser.add_argument('--scheduler-regression', action='store_true',
                        help='Use independent non-SMP production-configuration scheduler regression images')
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--runtime-probe', action='store_true')
    parser.add_argument('--virtio-gpu', action='store_true', help='Require real VirtIO GPU initialization in desktop mode')
    parser.add_argument('--virtio-net', action='store_true', help='Require modern VirtIO-net instead of E1000')
    irq_group = parser.add_mutually_exclusive_group()
    irq_group.add_argument('--expect-apic', action='store_true', help='Require actual APIC PIT delivery')
    irq_group.add_argument('--expect-apic-fallback', action='store_true', help='Require safe PIC fallback when APIC prerequisites are unavailable')
    parser.add_argument('--hpet-mode', choices=('ready', 'absent', 'acpi-unavailable'),
                        help='Require HPET read-only discovery, disabled QEMU HPET, or unavailable trusted ACPI root')
    parser.add_argument('--expect-clocksource', choices=('pit', 'hpet', 'fallback', 'invalid'),
                        default='pit', help='Require the selected monotonic clock source and its cross-check')
    parser.add_argument('--clockfault', choices=('stall', 'regression', 'configuration'),
                        help='Require runtime clock failure and continuous PIT recovery')
    parser.add_argument('--expect-clockevent',
                        choices=('ownership', 'calibrated', 'calibration-rejected', 'lapic', 'legacy-retained', 'unavailable', 'invalid', 'unsupported', 'reference-required'),
                        help='Require the expected Local APIC timer discovery or ownership result')
    parser.add_argument('--deterministic', action='store_true', help='Use a separate TCG instruction-count virtual-time diagnostic fixture')
    parser.add_argument('--clockevent-fault', action='store_true', help='Require actual LAPIC stop and PIT watchdog recovery')
    parser.add_argument('--netirq', choices=('poll', 'intx', 'msix', 'invalid', 'conflict'), help='Require the requested network interrupt policy')
    parser.add_argument('--expect-netirq-rejected', action='store_true', help='Require explicit rejection of an unavailable firmware PIC level route')
    parser.add_argument('--watchdog-fault', action='store_true', help='Require actual PIT-driven main-context stall detection and recovery')
    args = parser.parse_args()
    if args.cpu_count != 1 and not args.irq_affinity_regression:
        parser.error('--cpu-count above one requires --irq-affinity-regression')
    if sum((args.scheduler_regression, args.idle_regression, args.one_shot_regression, args.deadline_regression, args.idle_one_shot_regression, args.irq_affinity_regression, args.phase56_final)) > 1:
        parser.error('Select only one independent regression image directory')
    if args.irq_affinity_regression:
        if (not args.firmware or not args.expect_apic or not args.runtime_probe or
                args.expect_clocksource != 'pit' or args.expect_clockevent or
                args.clockfault or args.clockevent_fault or args.watchdog_fault or
                args.netirq not in (None, 'msix') or args.expect_netirq_rejected):
            parser.error('--irq-affinity-regression requires UEFI, APIC, PIT and runtime probe without fault fixtures')
        WORK = WORK / 'irq-affinity'
    if args.one_shot_regression or args.idle_one_shot_regression:
        if (args.scheduler_regression or args.idle_regression or not args.firmware or
                not args.expect_apic or not args.runtime_probe or
                args.expect_clocksource != 'hpet' or args.expect_clockevent != 'calibrated' or
                args.clockfault or args.clockevent_fault or args.watchdog_fault or
                args.netirq or args.expect_netirq_rejected):
            parser.error('--one-shot-regression requires UEFI, APIC, HPET, calibrated clockevent and runtime probe without other fixtures')
        WORK = WORK / ('idle-one-shot' if args.idle_one_shot_regression else 'one-shot-regression')
    if args.phase56_final:
        if (not args.runtime_probe or args.expect_apic or args.expect_apic_fallback or
                args.clockfault or args.expect_clockevent or args.clockevent_fault or
                args.netirq or args.expect_netirq_rejected or args.watchdog_fault or
                args.hpet_mode or args.expect_clocksource != 'pit' or args.deterministic):
            parser.error('--phase56-final requires runtime probe and normal PIC/PIT configuration')
        WORK = WORK / 'phase56-final'
    if args.scheduler_regression or args.idle_regression or args.deadline_regression:
        if (not args.runtime_probe or args.expect_apic or args.expect_apic_fallback or
                args.clockfault or args.expect_clockevent or args.clockevent_fault or
                args.netirq or args.expect_netirq_rejected or args.watchdog_fault or
                args.hpet_mode or args.expect_clocksource != 'pit' or args.deterministic):
            parser.error('--scheduler-regression requires --runtime-probe and default PIC/PIT without experimental fixtures')
        WORK = WORK / ('deadline-regression' if args.deadline_regression else
                       'idle-regression' if args.idle_regression else 'scheduler-regression')
    if args.watchdog_fault and (not args.runtime_probe or args.expect_apic or
            args.expect_apic_fallback or args.expect_clocksource != 'pit' or
            args.expect_clockevent or args.clockfault or args.clockevent_fault or args.netirq or
            args.expect_netirq_rejected or args.hpet_mode):
        parser.error('--watchdog-fault requires --runtime-probe and default PIC/PIT without other experimental fixtures')
    if args.netirq == 'msix' and not args.virtio_net:
        parser.error('--netirq msix requires --virtio-net')
    if args.expect_netirq_rejected and (args.netirq != 'intx' or not args.firmware or args.expect_apic or args.expect_apic_fallback):
        parser.error('--expect-netirq-rejected requires UEFI, PIC and --netirq intx')
    if args.netirq and (args.clockfault or args.clockevent_fault or args.expect_apic_fallback):
        parser.error('--netirq currently excludes clock fault and APIC fallback fixtures')
    if args.clockevent_fault and (args.clockfault or not args.expect_apic or args.expect_clocksource != 'hpet' or args.expect_clockevent != 'lapic' or not args.runtime_probe):
        parser.error('--clockevent-fault requires LAPIC, APIC, HPET and runtime probe acceptance options and excludes --clockfault')
    if args.expect_clockevent in ('calibrated', 'lapic') and (not args.expect_apic or args.expect_clocksource != 'hpet' or not args.runtime_probe):
        parser.error('Calibration acceptance requires --expect-apic --expect-clocksource hpet --runtime-probe')
    if args.expect_clockevent == 'ownership' and (not args.expect_apic or args.expect_clocksource != 'hpet' or not args.runtime_probe):
        parser.error('Ownership acceptance requires --expect-apic --expect-clocksource hpet --runtime-probe')
    if args.clockfault and (args.expect_clocksource != 'hpet' or args.hpet_mode != 'ready' or not args.runtime_probe):
        parser.error('--clockfault requires --expect-clocksource hpet --hpet-mode ready --runtime-probe')
    if args.expect_clocksource == 'hpet' and not args.firmware:
        parser.error('HPET clock source tests require UEFI firmware')
    if args.expect_clocksource == 'hpet' and args.hpet_mode in ('absent', 'acpi-unavailable'):
        parser.error('HPET clock source requires an available HPET device')
    if args.hpet_mode in ('ready', 'absent') and not args.firmware:
        parser.error('HPET ready/absent tests require UEFI firmware')
    if args.hpet_mode == 'acpi-unavailable' and args.firmware:
        parser.error('ACPI unavailable test requires the default SeaBIOS fixture')
    if args.virtio_gpu and args.mode != 'desktop':
        parser.error('--virtio-gpu requires --mode desktop')
    if not args.qemu:
        parser.error('QEMU executable not found')
    for mode in ('desktop', 'headless') if args.mode == 'both' else (args.mode,):
        for network in (False, True):
            run_case(args.qemu, mode, network, args.firmware, args.runtime_probe, args.virtio_gpu, args.virtio_net, args.expect_apic, args.expect_apic_fallback, args.hpet_mode, args.expect_clocksource, args.clockfault, args.expect_clockevent, args.deterministic, args.clockevent_fault, args.netirq, args.expect_netirq_rejected, args.watchdog_fault, args.cpu_count)


if __name__ == '__main__':
    main()
