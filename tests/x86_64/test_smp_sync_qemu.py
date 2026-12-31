"""Verify actual isolated SMP synchronization on BIOS QEMU vCPUs."""
import argparse
import re
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/smp-sync'


def run_case(qemu, mode, cpus):
    label = '%s-%dcpu-bios' % (mode, cpus)
    serial = WORK / (label + '.log')
    stderr = WORK / (label + '.stderr.log')
    image = WORK / (mode + '.iso')
    assert image.is_file(), image
    serial.write_bytes(b'')
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-accel', 'tcg',
               '-m', '512', '-smp', str(cpus), '-cdrom', str(image),
               '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-nic', 'none', '-serial', 'file:' + str(serial),
               '-no-reboot', '-no-shutdown']
    if mode == 'headless':
        command += ['-vga', 'none']
    authorized = '[SMP-SYNC-FIXTURE] AUTHORIZED; INDEPENDENT WORK GATE REQUIRED'
    prepared = '[SMP-SYNC] CPU LOCAL CONTEXTS PUBLISHED; WORK WAITING'
    publication = '[AP-MULTI-EXECUTE] STARTUP RESOURCES PUBLISHED'
    identity = '[SMP-SYNC] REAL CPU IDENTITY AND PRIVATE CONTEXT PASS'
    irq = '[SMP-SYNC] IRQ SAVE RESTORE AND NESTED GUARD PASS'
    counters = '[SMP-SYNC] ATOMIC COUNTERS AND LOCK MUTUAL EXCLUSION PASS'
    locks = '[SMP-SYNC] LOCK ORDER AND ALL WORKER RESULTS PASS'
    summary = '[SMP-SYNC] PARTICIPANTS=%d ITERATIONS PER CPU=10000; BSP SCHEDULER RETAINED' % cpus
    ipi = ('[SMP-IPI] ALL DIRECTED PROBES ACKNOWLEDGED; AP RECEIVERS STOPPED'
           if cpus > 1 else '[SMP-IPI] NO AUXILIARY CPU; NO IPI SENT')
    runtime = '[RUNTIME] READY ' + mode.upper()
    execution = ('[AP-MULTI-EXECUTE] ALL TARGET APS PARKED; BSP SCHEDULER RETAINED'
                 if cpus > 1 else '[AP-MULTI-EXECUTE] NO AUXILIARY CPU; BSP RETAINED')
    memory = ('[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS; ALL CLAIMS RELEASED; UNPUBLISHED'
              if cpus > 1 else '[AP-MULTI-MEMORY] NO AUXILIARY CPU; NO WRITE AUTHORIZED')
    context = ('[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED; UNARMED; RESOURCES RECLAIMED'
               if cpus > 1 else '[AP-MULTI-CONTEXT] NO AUXILIARY CPU; NO CONTEXT PREPARED')
    loader = '[AP-MULTI-PREPARE] ALL SEVEN LOADER PAGES VERIFIED; READ ONLY'
    slots = ['[AP-MULTI-PREPARE] SLOT=%d LOADER PAGE VERIFIED' % id for id in range(1, 8)]
    parked = ['[AP-MULTI-EXECUTE] SLOT=%d PRIVATE DESCRIPTORS ACTIVE; AP PARKED' % id
              for id in range(1, cpus)]
    tlb = [
        '[SMP-TLB] ALL PARTICIPANTS VERIFIED OLD MAPPING',
        '[SMP-TLB] ATOMIC LEAF REPLACEMENT AND LOCAL INVALIDATION PASS',
        '[SMP-TLB] ALL TARGETS ACKNOWLEDGED NEW MAPPING',
        '[SMP-TLB] ALL ORIGINAL CR3 RESTORED; PRIVATE RESOURCES RECLAIMED',
        '[SMP-TLB] PARTICIPANTS=%d REMOTE ACKS=%d; BSP SCHEDULER RETAINED' % (cpus, cpus - 1),
    ]
    scheduler_stack = [
        '[SMP-SCHED-STACK] REAL PRIVATE STACK EXECUTION PASS',
        '[SMP-SCHED-STACK] OWNER RETURN CONTRACT AND ORIGINAL CR3 PASS',
        '[SMP-SCHED-STACK] ALL TASKS TERMINAL; METADATA RETIRED',
        '[SMP-SCHED-STACK] PARTICIPANTS=%d CALLS PER CPU=1000; BSP SCHEDULER RETAINED' % cpus,
    ]
    migration = [
        '[SMP-SCHED-MIGRATION] PERSISTENT RING0 CONTEXT PASS',
        '[SMP-SCHED-MIGRATION] EXCLUSIVE OWNERSHIP AND SOURCE STACK RELEASE PASS',
        '[SMP-SCHED-MIGRATION] NESTED FRAMES CHECKSUM AND TERMINAL RETIREMENT PASS',
        '[SMP-SCHED-MIGRATION] PARTICIPANTS=%d YIELDS PER CPU=1000; BSP SCHEDULER RETAINED' % cpus,
    ]
    fpu = [
        '[SMP-FPU] LEGACY CPU CAPABILITIES AND CONTROL REGISTERS PASS',
        '[SMP-FPU] SIXTEEN XMM REGISTERS AND FRESH CONTEXT ISOLATION PASS',
        '[SMP-FPU] ORIGINAL CPU STATE AND CONTROL REGISTERS RESTORED',
        '[SMP-FPU] PARTICIPANTS=%d ROUNDS PER CPU=1000; LEGACY ONLY' % cpus,
    ]
    fpu_migration = [
        '[SMP-FPU-MIGRATION] PERSISTENT INTEGER X87 AND SSE CONTEXT PASS',
        '[SMP-FPU-MIGRATION] TASK AND PER CPU SCHEDULER STATES ISOLATED',
        '[SMP-FPU-MIGRATION] ORIGINAL CPU STATE RESTORED BEFORE HANDOFF',
        '[SMP-FPU-MIGRATION] PARTICIPANTS=%d YIELDS PER CPU=1000; LEGACY ONLY' % cpus,
    ]
    user = [
        '[SMP-USER] PRIVATE AP RING3 ENTRY AND RETURN CONTRACT PASS',
        '[SMP-USER] RESTRICTED SOFTWARE GATE AND USER FAULT ISOLATION PASS',
        '[SMP-USER] ORIGINAL CR3 IDT RSP0 CR0 RESTORED; PRIVATE PAGES RECLAIMED',
        '[SMP-USER] AUXILIARY CPUS=%d CASES PER AP=7; INTEGER ONLY' % (cpus - 1),
    ]
    user_migration = [
        '[SMP-USER-MIGRATION] PERSISTENT RING3 REGISTERS FLAGS AND STACK PASS',
        '[SMP-USER-MIGRATION] EXCLUSIVE DISPATCH AND SOURCE CPU RESTORATION PASS',
        '[SMP-USER-MIGRATION] TERMINAL TASK AND ADDRESS SPACE RETIRED',
        '[SMP-USER-MIGRATION] AUXILIARY CPUS=%d YIELDS PER AP=1000; INTEGER ONLY' % (cpus - 1),
    ]
    preempt = [
        '[SMP-USER-PREEMPT] NON YIELDING RING3 HARDWARE TIMER PREEMPTION PASS',
        '[SMP-USER-PREEMPT] PERSISTENT REGISTERS AND EXCLUSIVE MIGRATION PASS',
        '[SMP-USER-PREEMPT] TIMER EOI AND PRIVATE CPU STATE RESTORATION PASS',
        '[SMP-USER-PREEMPT] TERMINAL TASK AND ADDRESS SPACE RETIRED',
        '[SMP-USER-PREEMPT] AUXILIARY CPUS=%d TIMER INTERRUPTS PER AP=32; INTEGER ONLY' % (cpus - 1),
    ]
    fpu_preempt = [
        '[SMP-USER-FPU-PREEMPT] NON YIELDING RING3 SSE ARITHMETIC PASS',
        '[SMP-USER-FPU-PREEMPT] PERSISTENT INTEGER X87 AND SSE CONTEXT PASS',
        '[SMP-USER-FPU-PREEMPT] ORIGINAL FPU CR0 CR4 RESTORED BEFORE HANDOFF',
        '[SMP-USER-FPU-PREEMPT] TIMER EOI AND TERMINAL ADDRESS SPACE RETIREMENT PASS',
        '[SMP-USER-FPU-PREEMPT] AUXILIARY CPUS=%d TIMER INTERRUPTS PER AP=32; LEGACY ONLY' % (cpus - 1),
    ]
    allocator = [
        '[SMP-ALLOC] PRODUCTION PMM AND HEAP CONCURRENT OPERATIONS PASS',
        '[SMP-ALLOC] LIVE ALLOCATION DISJOINTNESS AND PAYLOAD INTEGRITY PASS',
        '[SMP-ALLOC] INVALID RELEASE REJECTION AND IRQ RESTORATION PASS',
        '[SMP-ALLOC] PHYSICAL AND HEAP ACCOUNTING BASELINES RESTORED',
        '[SMP-ALLOC] PARTICIPANTS=%d ROUNDS PER CPU=1000 PAIRS PER ROUND=4' % cpus,
    ]
    vmm = [
        '[SMP-VMM] CONCURRENT PRIVATE ADDRESS SPACE LIFECYCLES PASS',
        '[SMP-VMM] REAL CR3 ACTIVATION AND PRIVATE DATA ISOLATION PASS',
        '[SMP-VMM] MAPPING PERMISSIONS AND EMPTY TABLE RECLAMATION PASS',
        '[SMP-VMM] ACTIVE RETIREMENT REJECTED; PHYSICAL BASELINE RESTORED',
        '[SMP-VMM] PARTICIPANTS=%d ROUNDS PER CPU=128 MAPPINGS PER ROUND=3' % cpus,
        '[SMP-VMM] EXCLUSIVE HARDWARE OWNER AND POST-DEPARTURE REACQUISITION PASS',
        '[SMP-VMM] OWNERS=1 REMOTE REJECTIONS=%02d' % (4 * (cpus - 1)),
    ]
    user_copy = [
        '[SMP-USER-COPY] ACTIVE AND INACTIVE ADDRESS SPACE TRANSFERS PASS',
        '[SMP-USER-COPY] CROSS PAGE VALIDATION AND NO PARTIAL TRANSFER PASS',
        '[SMP-USER-COPY] REMOTE HARDWARE OWNERSHIP REJECTION PASS',
    ]
    manager_boundary = [
        '[SMP-MANAGER] BSP EXECUTION AUTHORIZED; FOREIGN CPU ENTRY REJECTED',
        '[SMP-MANAGER] UNAUTHORIZED APS VERIFIED=%d; CR3 AND IRQ PRESERVED' % (cpus-1),
    ]
    manager_ap = [
        '[SMP-MANAGER-AP] REAL CPL3 DISPATCH MIGRATION AND RECLAIM PASS',
        '[SMP-MANAGER-AP] BSP REGISTRY CONCURRENT WITH AP EXECUTION; 32 LIFECYCLES PASS',
        '[SMP-MANAGER-AP] FORBIDDEN SYSCALL DENIED; INTEGER CONTEXT PRESERVED',
        '[SMP-MANAGER-AP] NON-YIELDING PROCESS HARDWARE PREEMPTION PASS',
        '[SMP-MANAGER-AP] PERSISTENT X87 SSE CONTEXT AND SOURCE CPU RESTORATION PASS',
        '[SMP-MANAGER-AP] TIMER ACKNOWLEDGMENT AND OWNER RELEASE PASS',
        '[SMP-MANAGER-AP] TIMER BUDGET TERMINATION AND TWO PROCESS RECLAIM PASS',
        '[SMP-MANAGER-AP] CR3 TSS IDT RETURN RESTORED; BSP ONLY AUTHORIZATION RESTORED',
        '[SMP-MANAGER-AP] INDEPENDENT PROCESS CONTEXTS AND 65 TRAP BARRIERS PASS',
        '[SMP-MANAGER-AP] MULTIPLE AP PROCESS EXECUTION OVERLAP VERIFIED' if cpus > 2 else '[SMP-MANAGER-AP] SINGLE AP PROCESS EXECUTION; MULTI-AP OVERLAP SKIPPED',
        '[SMP-MANAGER-AP] BSP LOG PROXY; 32 REQUESTS PER AP; GENERATION WAKE AND RETIREMENT PASS',
    ] if cpus > 1 else [
        '[SMP-MANAGER-AP] NO AUXILIARY CPU; DISPATCH SKIPPED',
    ]
    ordered = [authorized, *slots, loader, memory, context, prepared,
               execution, identity, irq, counters, locks, *scheduler_stack, *migration, *fpu, *fpu_migration, *user, *user_migration, *preempt, *fpu_preempt, *allocator, *vmm, *user_copy, *manager_boundary, *manager_ap, summary, ipi, *tlb, runtime]
    required = ordered + [
        '[PROC-SCHED] PRODUCTION FIFO CAPACITY GENERATION AND RETIREMENT PASS',
        '[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS',
        '[PROC] SELF TEST PASS',
        '[TTY] BLOCKING READINESS AND TIMEOUT PASS', '[TTY] BLOCKED TERMINATION AND WAIT GENERATION REUSE PASS', '[GUIIPC] RING3 EVENT WAIT AND GENERATION RECLAIM PASS', '[TIMER-WAIT] RING3 DEADLINE CANCELLATION AND RECLAIM PASS', '[WORKER] RING3 WAIT COMPLETION CANCELLATION AND RECLAIM PASS',
        '[TTY] RING3 ABI AND LIFECYCLE PASS',
        '[FILE-VIEW] RING3 PATH ISOLATION AND REAP PASS',
        '[CPU-TOPOLOGY] MADT READY',
        '[CPU-TOPOLOGY] ENABLED CPUS=%d\n' % cpus,
        '[CPU-TOPOLOGY] RUNNING CPUS=1\n',
        '[CPU-RUNTIME] REGISTERED CPUS=%d\n' % cpus,
        '[CPU-RUNTIME] BSP GDT TSS IST ACTIVE PASS',
        '[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS',
        '[CPU-STARTUP] STARTED CPUS=%d\n' % cpus,
        '[CPU-STARTUP] PARKED APS=%d\n' % (cpus - 1),
        '[CPU-STARTUP] UNCERTAIN APS=0\n',
        '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
        '[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED',
        '[IRQ] APIC BACKEND ACTIVE', '[IRQ] APIC PIT DELIVERY PASS',
        '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP']
    forbidden = ['[SMP-SYNC-FIXTURE] DENIED', 'EXECUTION NOT ENABLED',
                 '[SMP-IPI] FAILED', '[SMP-TLB] FAILED', '[SMP-TLB-TIMEOUT]',
                 ('[SMP-IPI] NO AUXILIARY CPU' if cpus > 1 else
                  '[SMP-IPI] ALL DIRECTED PROBES ACKNOWLEDGED'),
                 '[SMP-SYNC] FAILED', '[SMP-SYNC] WORK PREPARATION DENIED OR FAILED',
                 '[SMP-SYNC] DENIED', '[AP-MULTI-PREPARE] DENIED OR FAILED',
                 '[AP-MULTI-MEMORY] FAILED', '[AP-MULTI-MEMORY] DENIED',
                 '[AP-MULTI-CONTEXT] FAILED', '[AP-MULTI-CONTEXT] DENIED',
                 '[AP-MULTI-EXECUTE] FAILED', '[AP-MULTI-EXECUTE] DENIED',
                 '[AP-MULTI-EXECUTE] STARTUP UNCERTAIN',
                 '[AP-MULTI-EXECUTE] STATE RECORD FAILED',
                 '[AP-MULTI-EXECUTE] RESOURCE PREPARATION FAILED',
                 '[AP-MULTI-EXECUTE] PUBLICATION FAILED',
                 '[AP-MULTI-TIMEOUT]', '[AP-TIMEOUT]',
                 '[AP-EXECUTE] INIT SENT', '[AP-EXECUTE] SIPI SENT',
                 '[CPU] EXCEPTION FAILED', 'SELF TEST FAILED',
                 '[IRQ] APIC ROLLBACK FAILED', '[RUNTIME-PROBE] FAIL']
    if cpus > 1:
        required.extend([publication, *parked,
                         '[AP-MULTI-EXECUTE] ALL PRIVATE RESOURCES RETAINED; SCHEDULABLE BSP ONLY'])
    else:
        forbidden.extend([publication, '[AP-MULTI-EXECUTE] SLOT=', 'INIT SENT', 'SIPI SENT'])
    if mode == 'headless':
        forbidden.append('[FB] READY')

    def verify(text):
        assert all(marker in text for marker in required), serial
        affinity = '[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED'
        assert text.count(affinity) == 1, serial
        assert text.index(affinity) < text.index('[IRQ] APIC BACKEND ACTIVE') < text.index('[IRQ] APIC PIT DELIVERY PASS'), serial
        assert 'BSP ROUTE READBACK FAILED' not in text, serial
        assert 'UNAUTHORIZED TARGET ACCEPTED' not in text, serial
        assert not any(marker in text for marker in forbidden), serial
        assert all(text.count(marker) == 1 for marker in ordered), serial
        assert text.count('[SMP-TLB]') == len(tlb), serial
        assert text.count('[SMP-SCHED-STACK]') == len(scheduler_stack), serial
        assert text.count('[SMP-SCHED-MIGRATION]') == len(migration), serial
        assert text.count('[SMP-FPU]') == len(fpu), serial
        assert text.count('[SMP-FPU-MIGRATION]') == len(fpu_migration), serial
        assert text.count('[SMP-USER]') == len(user), serial
        assert text.count('[SMP-USER-MIGRATION]') == len(user_migration), serial
        assert text.count('[SMP-USER-PREEMPT]') == len(preempt), serial
        assert text.count('[SMP-USER-FPU-PREEMPT]') == len(fpu_preempt), serial
        assert text.count('[SMP-ALLOC]') == len(allocator), serial
        assert text.count('[SMP-VMM]') == len(vmm), serial
        assert text.count('[SMP-USER-COPY]') == len(user_copy), serial
        assert text.count('[SMP-MANAGER]') == len(manager_boundary), serial
        assert text.count('[SMP-MANAGER-AP]') == len(manager_ap), serial
        # Each AP has a distinct printable four-byte user log token.
        # Check actual serial output independently of kernel PASS markers.
        for logical_id in range(1, 8):
            expected_writes = 32 if logical_id < cpus else 0
            assert text.count('%dUPC' % logical_id) == expected_writes, serial
        assert '?UPC' not in text, serial
        assert '[SMP-MANAGER-DIAG]' not in text, serial
        assert '[PROC] ASSERT FAILED' not in text, serial
        positions = [text.index(marker) for marker in ordered]
        assert positions == sorted(positions), serial
        assert text.count('[AP-MULTI-EXECUTE] INIT SENT') == cpus - 1, serial
        assert text.count('[AP-MULTI-EXECUTE] SIPI SENT') == cpus - 1, serial
        assert text.count('[AP-MULTI-EXECUTE] SLOT=') == cpus - 1, serial
        if parked:
            cursor = text.index(publication)
            assert text.index(prepared) < cursor, serial
            assert text.index('[IRQ] APIC PIT DELIVERY PASS') < cursor, serial
            for marker in parked:
                assert text.count(marker) == 1, serial
                cursor = text.index('[AP-MULTI-EXECUTE] INIT SENT', cursor + 1)
                cursor = text.index('[AP-MULTI-EXECUTE] SIPI SENT', cursor + 1)
                cursor = text.index(marker, cursor + 1)
            assert cursor < text.index(execution) < text.index(identity), serial
        entries = re.findall(r'\[CPU-RUNTIME\] LOGICAL ID=(\d+) APIC ID=(\d+) (BSP ONLINE|AP DISCOVERED)', text)
        assert len(entries) == cpus, entries
        assert [int(item[0]) for item in entries] == list(range(cpus)), entries
        assert len({int(item[1]) for item in entries}) == cpus, entries
        assert entries[0][2] == 'BSP ONLINE', entries
        assert all(item[2] == 'AP DISCOVERED' for item in entries[1:]), entries
        startup = re.findall(r'\[CPU-STARTUP\] LOGICAL ID=(\d+) APIC ID=(\d+) (PARKED|DISCOVERED|STARTUP PENDING|STARTUP UNCERTAIN)', text)
        assert startup == [(item[0], item[1], 'PARKED') for item in entries[1:]], startup
        for field, expected in (('STARTED CPUS', cpus), ('PARKED APS', cpus - 1),
                                ('UNCERTAIN APS', 0), ('SCHEDULABLE CPUS', 1)):
            values = re.findall(r'\[CPU-STARTUP\] ' + field + r'=(\d+)', text)
            assert values == [str(expected)], (field, values, serial)

    with stderr.open('wb') as errors:
        process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=errors)
        try:
            deadline = time.monotonic() + 90
            text = ''
            while time.monotonic() < deadline:
                assert process.poll() is None, (label, process.returncode, stderr)
                text = serial.read_text(errors='replace')
                for marker in forbidden:
                    assert marker not in text, (label, marker, serial)
                if all(marker in text for marker in required):
                    verify(text)
                    time.sleep(1)
                    assert process.poll() is None, serial
                    verify(serial.read_text(errors='replace'))
                    print('[PASS]', label,
                          'PARTICIPANTS=%d VERIFIED UPDATES=%d RING0 STACK CALLS=%d DIRECTED IPI ACKS=%d TLB REMOTE ACKS=%d; SCHEDULABLE=1' %
                          (cpus, cpus * 10000, cpus * 1000, (cpus - 1) * 16, cpus - 1), flush=True)
                    return
                time.sleep(0.1)
            raise RuntimeError((label, [marker for marker in required if marker not in text], serial))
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
    parser.add_argument('--mode', choices=('desktop', 'headless', 'both'), default='both')
    parser.add_argument('--cpus', type=int, nargs='+', choices=(1, 2, 4, 8), default=[1, 2, 4, 8])
    args = parser.parse_args()
    assert Path(args.qemu).is_file(), args.qemu
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    passed = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus)
            passed += 1
    print('[PASS] Real CPU synchronization QEMU acceptance %d/%d' % (passed, len(modes) * len(args.cpus)), flush=True)


if __name__ == '__main__':
    main()
