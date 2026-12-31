"""Check the compile-only SMP worker's explicit kernel dependency contract."""
import subprocess
import sys

# Exact permitted kernel dependencies. New dependencies require review;
# never permit arbitrary GraphOS symbols or compiler runtime functions.
ALLOWED = set('''
GraphOS::Memory::KernelHeap::ready()
GraphOS::Memory::KernelHeap::stats()
GraphOS::Memory::KernelHeap::release(void*)
GraphOS::Memory::KernelHeap::allocate(unsigned long)
GraphOS::Memory::VirtualMemory::mmio_mapping(unsigned long)
GraphOS::Memory::VirtualMemory::activate_kernel()
GraphOS::Memory::VirtualMemory::active_directory()
GraphOS::Memory::VirtualMemory::kernel_directory()
GraphOS::Memory::VirtualMemory::validate_user_range(GraphOS::Memory::AddressSpace const&, unsigned long, unsigned int, bool)
GraphOS::Memory::VirtualMemory::supervisor_executable(unsigned long, unsigned long)
GraphOS::Memory::VirtualMemory::map(GraphOS::Memory::AddressSpace&, unsigned long, unsigned long, bool)
GraphOS::Memory::VirtualMemory::unmap(GraphOS::Memory::AddressSpace&, unsigned long, unsigned long&)
GraphOS::Memory::VirtualMemory::create(GraphOS::Memory::AddressSpace&)
GraphOS::Memory::VirtualMemory::destroy(GraphOS::Memory::AddressSpace&)
GraphOS::Memory::VirtualMemory::activate(GraphOS::Memory::AddressSpace const&)
GraphOS::Memory::VirtualMemory::translate(unsigned long, unsigned long)
GraphOS::Memory::PhysicalMemory::ready()
GraphOS::Memory::PhysicalMemory::stats()
GraphOS::Memory::PhysicalMemory::release(unsigned long, unsigned int)
GraphOS::Memory::PhysicalMemory::allocate(unsigned int, unsigned int)
GraphOS::Process::UserMemory::copy_to_user(GraphOS::Memory::AddressSpace const&, unsigned long, void const*, unsigned int)
GraphOS::Process::UserMemory::copy_from_user(GraphOS::Memory::AddressSpace const&, void*, unsigned long, unsigned int)
GraphOS::Process::RestrictedDispatch64::revoke_completed(unsigned int)
GraphOS::Process::RestrictedDispatch64::authorize_arrived(unsigned int)
GraphOS::Process::RestrictedDispatch64::verify_and_reclaim(unsigned int)
GraphOS::Process::RestrictedDispatch64::exercise_registry_concurrent()
GraphOS::Process::RestrictedDispatch64::execute(unsigned int, GraphOS::X86::SchedulerReturn64::StackRange, GraphOS::Platform::CpuRuntime::PrivateResources&)
GraphOS::Process::RestrictedDispatch64::prepare(GraphOS::Platform::CpuRuntime::Table const&, unsigned long)
GraphOS::Process::Manager::initialize()
GraphOS::Process::Manager::current_pid()
GraphOS::Process::Manager::dispatch_one()
GraphOS::Process::Manager::handle_timer(GraphOS::X86::InterruptFrame64*)
GraphOS::Process::Manager::handle_user_fault(GraphOS::X86::InterruptFrame64*)
GraphOS::Process::Manager::create_test_process(unsigned char const*, unsigned int)
GraphOS::Process::Manager::handle_control_call(GraphOS::X86::InterruptFrame64*)
GraphOS::Process::Manager::authorize_legacy_fpu(unsigned int)
GraphOS::Process::Manager::handle_input_preemption(GraphOS::X86::InterruptFrame64*)
GraphOS::Process::Manager::reap(unsigned int)
GraphOS::Process::Manager::ready()
GraphOS::Process::Manager::inspect(unsigned int, GraphOS::Process::ProcessInfo&)
GraphOS::Process::Manager::self_test()
GraphOS::Process::Manager::terminate(unsigned int, unsigned int)
GraphOS::Platform::ApicProbe::local()
ap_enter_preemptible_user64
ap_enter_user64
ap_fpu_preempt_program_after_inc
ap_fpu_preempt_program_after_mov
ap_fpu_preempt_program_after_xor
ap_fpu_preempt_program_end
ap_fpu_preempt_program_start
ap_preempt_program_after_inc
ap_preempt_program_end
ap_preempt_program_start
ap_runtime_spurious_entry64
ap_terminal_exception64
ap_user_migration_program_end
ap_user_migration_program_start
ap_user_migration_resume
ap_user_migration_terminal
ap_user_vector128
ap_user_vector13
ap_user_vector14
ap_user_vector226
ap_user_vector6
ap_user_vector7
scheduler_context_entry64
scheduler_context_switch64
scheduler_fpu_switch64
scheduler_stack_call64
stack_bottom
stack_top
'''.strip().splitlines())

REQUIRED = {
    'scheduler_context_switch64',
    'scheduler_fpu_switch64',
    'scheduler_stack_call64',
    'ap_enter_preemptible_user64',
    'GraphOS::Process::RestrictedDispatch64::execute(unsigned int, GraphOS::X86::SchedulerReturn64::StackRange, GraphOS::Platform::CpuRuntime::PrivateResources&)',
}


def validate(symbols):
    unexpected = symbols - ALLOWED
    missing = REQUIRED - symbols
    if unexpected or missing:
        raise ValueError('Unexpected dependencies: %r; missing worker coverage: %r' %
                         (sorted(unexpected), sorted(missing)))


def main():
    if len(sys.argv) != 2:
        raise SystemExit('Usage: check_smp_worker_symbols.py OBJECT')
    output = subprocess.check_output(['nm', '-uC', sys.argv[1]], text=True)
    symbols = set()
    for line in output.splitlines():
        fields = line.strip().split(None, 1)
        if len(fields) != 2 or fields[0] != 'U':
            raise SystemExit('Unexpected nm entry: ' + line)
        symbols.add(fields[1])
    validate(symbols)
    # Ensure the checker itself rejects both runtime dependencies and
    # unreviewed kernel dependencies rather than accepting a broad prefix.
    for forbidden in ('memcpy', 'memset', '__cxa_guard_acquire', '__stack_chk_fail',
                      '__atomic_fetch_add_8', 'GraphOS::UnexpectedDependency()'):
        try:
            validate(symbols | {forbidden})
        except ValueError:
            pass
        else:
            raise SystemExit('Dependency checker accepted ' + forbidden)
    try:
        validate(symbols - REQUIRED)
    except ValueError:
        pass
    else:
        raise SystemExit('Dependency checker accepted missing worker coverage')
    print('[PASS] SMP worker freestanding dependency contract: %d explicit kernel symbols; no unexpected runtime dependencies' % len(symbols))
    print('[PASS] Dependency checker negative acceptance 7/7')


if __name__ == '__main__':
    main()
