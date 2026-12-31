"""Verify deliberately withheld final TLB IPI and conservative retention."""
import argparse
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/runtime-acceptance/smp-sync/tlb-timeout'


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
    ordered = [
        '[SMP-SYNC-FIXTURE] AUTHORIZED; INDEPENDENT WORK GATE REQUIRED',
        '[SMP-SYNC] REAL CPU IDENTITY AND PRIVATE CONTEXT PASS',
        '[SMP-SYNC] IRQ SAVE RESTORE AND NESTED GUARD PASS',
        '[SMP-SYNC] ATOMIC COUNTERS AND LOCK MUTUAL EXCLUSION PASS',
        '[SMP-SYNC] LOCK ORDER AND ALL WORKER RESULTS PASS',
        '[SMP-SCHED-STACK] REAL PRIVATE STACK EXECUTION PASS',
        '[SMP-SCHED-STACK] OWNER RETURN CONTRACT AND ORIGINAL CR3 PASS',
        '[SMP-SCHED-STACK] ALL TASKS TERMINAL; METADATA RETIRED',
        '[SMP-SCHED-STACK] PARTICIPANTS=%d CALLS PER CPU=1000; BSP SCHEDULER RETAINED' % cpus,
        '[SMP-SCHED-MIGRATION] PERSISTENT RING0 CONTEXT PASS',
        '[SMP-SCHED-MIGRATION] EXCLUSIVE OWNERSHIP AND SOURCE STACK RELEASE PASS',
        '[SMP-SCHED-MIGRATION] NESTED FRAMES CHECKSUM AND TERMINAL RETIREMENT PASS',
        '[SMP-SCHED-MIGRATION] PARTICIPANTS=%d YIELDS PER CPU=1000; BSP SCHEDULER RETAINED' % cpus,
        '[SMP-FPU] LEGACY CPU CAPABILITIES AND CONTROL REGISTERS PASS',
        '[SMP-FPU] SIXTEEN XMM REGISTERS AND FRESH CONTEXT ISOLATION PASS',
        '[SMP-FPU] ORIGINAL CPU STATE AND CONTROL REGISTERS RESTORED',
        '[SMP-FPU] PARTICIPANTS=%d ROUNDS PER CPU=1000; LEGACY ONLY' % cpus,
        '[SMP-FPU-MIGRATION] PERSISTENT INTEGER X87 AND SSE CONTEXT PASS',
        '[SMP-FPU-MIGRATION] TASK AND PER CPU SCHEDULER STATES ISOLATED',
        '[SMP-FPU-MIGRATION] ORIGINAL CPU STATE RESTORED BEFORE HANDOFF',
        '[SMP-FPU-MIGRATION] PARTICIPANTS=%d YIELDS PER CPU=1000; LEGACY ONLY' % cpus,
        '[SMP-USER] PRIVATE AP RING3 ENTRY AND RETURN CONTRACT PASS',
        '[SMP-USER] RESTRICTED SOFTWARE GATE AND USER FAULT ISOLATION PASS',
        '[SMP-USER] ORIGINAL CR3 IDT RSP0 CR0 RESTORED; PRIVATE PAGES RECLAIMED',
        '[SMP-USER] AUXILIARY CPUS=%d CASES PER AP=7; INTEGER ONLY' % (cpus - 1),
        '[SMP-USER-MIGRATION] PERSISTENT RING3 REGISTERS FLAGS AND STACK PASS',
        '[SMP-USER-MIGRATION] EXCLUSIVE DISPATCH AND SOURCE CPU RESTORATION PASS',
        '[SMP-USER-MIGRATION] TERMINAL TASK AND ADDRESS SPACE RETIRED',
        '[SMP-USER-MIGRATION] AUXILIARY CPUS=%d YIELDS PER AP=1000; INTEGER ONLY' % (cpus - 1),
        '[SMP-USER-PREEMPT] NON YIELDING RING3 HARDWARE TIMER PREEMPTION PASS',
        '[SMP-USER-PREEMPT] PERSISTENT REGISTERS AND EXCLUSIVE MIGRATION PASS',
        '[SMP-USER-PREEMPT] TIMER EOI AND PRIVATE CPU STATE RESTORATION PASS',
        '[SMP-USER-PREEMPT] TERMINAL TASK AND ADDRESS SPACE RETIRED',
        '[SMP-USER-PREEMPT] AUXILIARY CPUS=%d TIMER INTERRUPTS PER AP=32; INTEGER ONLY' % (cpus - 1),
        '[SMP-USER-FPU-PREEMPT] NON YIELDING RING3 SSE ARITHMETIC PASS',
        '[SMP-USER-FPU-PREEMPT] PERSISTENT INTEGER X87 AND SSE CONTEXT PASS',
        '[SMP-USER-FPU-PREEMPT] ORIGINAL FPU CR0 CR4 RESTORED BEFORE HANDOFF',
        '[SMP-USER-FPU-PREEMPT] TIMER EOI AND TERMINAL ADDRESS SPACE RETIREMENT PASS',
        '[SMP-USER-FPU-PREEMPT] AUXILIARY CPUS=%d TIMER INTERRUPTS PER AP=32; LEGACY ONLY' % (cpus - 1),
        '[SMP-ALLOC] PRODUCTION PMM AND HEAP CONCURRENT OPERATIONS PASS',
        '[SMP-ALLOC] LIVE ALLOCATION DISJOINTNESS AND PAYLOAD INTEGRITY PASS',
        '[SMP-ALLOC] INVALID RELEASE REJECTION AND IRQ RESTORATION PASS',
        '[SMP-ALLOC] PHYSICAL AND HEAP ACCOUNTING BASELINES RESTORED',
        '[SMP-ALLOC] PARTICIPANTS=%d ROUNDS PER CPU=1000 PAIRS PER ROUND=4' % cpus,
        '[SMP-VMM] CONCURRENT PRIVATE ADDRESS SPACE LIFECYCLES PASS',
        '[SMP-VMM] REAL CR3 ACTIVATION AND PRIVATE DATA ISOLATION PASS',
        '[SMP-VMM] MAPPING PERMISSIONS AND EMPTY TABLE RECLAMATION PASS',
        '[SMP-VMM] ACTIVE RETIREMENT REJECTED; PHYSICAL BASELINE RESTORED',
        '[SMP-VMM] PARTICIPANTS=%d ROUNDS PER CPU=128 MAPPINGS PER ROUND=3' % cpus,
        '[SMP-VMM] EXCLUSIVE HARDWARE OWNER AND POST-DEPARTURE REACQUISITION PASS',
        '[SMP-VMM] OWNERS=1 REMOTE REJECTIONS=%02d' % (4 * (cpus - 1)),
        '[SMP-USER-COPY] ACTIVE AND INACTIVE ADDRESS SPACE TRANSFERS PASS',
        '[SMP-USER-COPY] CROSS PAGE VALIDATION AND NO PARTIAL TRANSFER PASS',
        '[SMP-USER-COPY] REMOTE HARDWARE OWNERSHIP REJECTION PASS',
        '[SMP-MANAGER] BSP EXECUTION AUTHORIZED; FOREIGN CPU ENTRY REJECTED',
        '[SMP-MANAGER] UNAUTHORIZED APS VERIFIED=%d; CR3 AND IRQ PRESERVED' % (cpus-1),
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
        '[SMP-SYNC] PARTICIPANTS=%d ITERATIONS PER CPU=10000; BSP SCHEDULER RETAINED' % cpus,
        '[SMP-TLB-TIMEOUT] FINAL TARGET DELIVERY WITHHELD',
        '[SMP-TLB-TIMEOUT] REAL PIT DEADLINE REACHED; MAILBOXES ABANDONED',
        '[SMP-TLB-TIMEOUT] INCOMPLETE INVALIDATION; RETIREMENT REJECTED',
        '[SMP-TLB-TIMEOUT] ALL ORIGINAL CR3 RESTORED; AP RECEIVERS STOPPED',
        '[SMP-TLB-TIMEOUT] RESOURCE RETENTION PASS; SIX PHYSICAL PAGES RETAINED',
        '[CPU-STARTUP] STARTED CPUS=%d\n' % cpus,
        '[CPU-STARTUP] PARKED APS=%d\n' % (cpus - 1),
        '[CPU-STARTUP] UNCERTAIN APS=0\n',
        '[CPU-STARTUP] SCHEDULABLE CPUS=1\n',
        '[RUNTIME] READY ' + mode.upper(),
        '[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP',
    ]
    required = ordered + ['[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED',
                          '[IRQ] APIC BACKEND ACTIVE', '[IRQ] APIC PIT DELIVERY PASS',
                          '[PROC-SCHED] PRODUCTION FIFO CAPACITY GENERATION AND RETIREMENT PASS',
                           '[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS',
                          '[PROC] SELF TEST PASS',
                          '[TTY] BLOCKING READINESS AND TIMEOUT PASS', '[TTY] BLOCKED TERMINATION AND WAIT GENERATION REUSE PASS', '[GUIIPC] RING3 EVENT WAIT AND GENERATION RECLAIM PASS', '[TIMER-WAIT] RING3 DEADLINE CANCELLATION AND RECLAIM PASS', '[WORKER] RING3 WAIT COMPLETION CANCELLATION AND RECLAIM PASS',
                          '[TTY] RING3 ABI AND LIFECYCLE PASS',
                          '[FILE-VIEW] RING3 PATH ISOLATION AND REAP PASS',
                          '[AP-MULTI-EXECUTE] ALL TARGET APS PARKED; BSP SCHEDULER RETAINED']
    forbidden = ['[SMP-IPI] FAILED', '[SMP-TLB] ', '[SMP-TLB-DIAG]',
                 '[SMP-IPI] ALL DIRECTED PROBES ACKNOWLEDGED',
                 '[SMP-SYNC] FAILED', '[SMP-SYNC-FIXTURE] DENIED',
                 '[SMP-SYNC] WORK PREPARATION DENIED OR FAILED',
                 '[AP-MULTI-EXECUTE] FAILED', '[AP-MULTI-EXECUTE] STARTUP UNCERTAIN',
                 '[CPU] EXCEPTION FAILED', 'SELF TEST FAILED', '[RUNTIME-PROBE] FAIL']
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
        assert [text.index(marker) for marker in ordered] == sorted(text.index(marker) for marker in ordered), serial
        assert text.count('[SMP-TLB-TIMEOUT]') == 5, serial
        assert text.count('[SMP-SCHED-STACK]') == 4, serial
        assert text.count('[SMP-SCHED-MIGRATION]') == 4, serial
        assert text.count('[SMP-FPU]') == 4, serial
        assert text.count('[SMP-FPU-MIGRATION]') == 4, serial
        assert text.count('[SMP-USER]') == 4, serial
        assert text.count('[SMP-USER-MIGRATION]') == 4, serial
        assert text.count('[SMP-USER-PREEMPT]') == 5, serial
        assert text.count('[SMP-USER-FPU-PREEMPT]') == 5, serial
        assert text.count('[SMP-ALLOC]') == 5, serial
        assert text.count('[SMP-VMM]') == 7, serial
        assert text.count('[SMP-USER-COPY]') == 3, serial
        assert text.count('[SMP-MANAGER]') == 2, serial
        assert text.count('[SMP-MANAGER-AP]') == 11, serial
        # Verify real service side effects and per-process data isolation.
        for logical_id in range(1, 8):
            expected_writes = 32 if logical_id < cpus else 0
            assert text.count('%dUPC' % logical_id) == expected_writes, serial
        assert '?UPC' not in text, serial
        assert '[SMP-MANAGER-DIAG]' not in text, serial
        assert '[PROC] ASSERT FAILED' not in text, serial
        assert text.count('[AP-MULTI-EXECUTE] INIT SENT') == cpus - 1, serial
        assert text.count('[AP-MULTI-EXECUTE] SIPI SENT') == cpus - 1, serial
        for logical_id in range(1, cpus):
            assert text.count('[AP-MULTI-EXECUTE] SLOT=%d PRIVATE DESCRIPTORS ACTIVE; AP PARKED' % logical_id) == 1, serial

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
                          'PARTICIPANTS=%d RING0 STACK CALLS=%d REMOTE ACKS=%d WITHHELD=1 RETAINED PAGES=6; SCHEDULABLE=1' %
                          (cpus, cpus * 1000, cpus - 2), flush=True)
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
    parser.add_argument('--cpus', type=int, nargs='+', choices=(2, 4, 8), default=[2, 4, 8])
    args = parser.parse_args()
    assert Path(args.qemu).is_file(), args.qemu
    modes = ('desktop', 'headless') if args.mode == 'both' else (args.mode,)
    passed = 0
    for mode in modes:
        for cpus in args.cpus:
            run_case(args.qemu, mode, cpus)
            passed += 1
    print('[PASS] SMP TLB missing-delivery timeout QEMU acceptance %d/%d' %
          (passed, len(modes) * len(args.cpus)), flush=True)


if __name__ == '__main__':
    main()
