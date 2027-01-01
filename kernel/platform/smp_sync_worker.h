#ifndef YUANXIANGOS_PLATFORM_SMP_SYNC_WORKER_H
#define YUANXIANGOS_PLATFORM_SMP_SYNC_WORKER_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error SMP synchronization worker is acceptance-only
#endif

#include "smp_work_gate.h"
#include "smp_scheduler_stack_fixture.h"
#include "smp_scheduler_migration_fixture.h"
#include "smp_fpu_fixture.h"
#include "smp_scheduler_fpu_migration_fixture.h"
#include "smp_user_fixture.h"
#include "smp_user_migration_fixture.h"
#include "smp_user_preempt_fixture.h"
#include "smp_user_fpu_preempt_fixture.h"
#include "smp_allocator_fixture.h"
#include "smp_vmm_fixture.h"
#include "smp_manager_boundary_fixture.h"
#include "../process/smp_restricted_dispatch64.h"

extern "C" uint8_t stack_bottom[];
extern "C" uint8_t stack_top[];
#include "cpu_local_access64.h"
#include "../sync/irq_spinlock.h"

namespace YuanxiangOS::Platform::SmpFixture {

constexpr uint32_t WorkerIterations = 10000;
constexpr uint32_t WorkerPollLimit = 100000000u;
constexpr uintptr_t InterruptFlag = 1u << 9;

struct alignas(64) WorkerResult {
    uint32_t logical_id;
    uint32_t apic_id;
    uint32_t iterations;
    bool initial_if;
    bool irq_restore_verified;
    bool context_verified;
    uintptr_t directory;
};

inline WorkGate gate;
inline CpuLocal::Storage local_storage;
inline WorkerResult results[CpuRuntime::MaxRuntimeCpus]{};
inline Sync::SpinLock shared_lock;
inline Sync::SpinLock inner_lock;
inline Sync::AtomicU64 atomic_counter;
inline Sync::AtomicU32 occupants;
inline uint64_t protected_counter = 0;

inline uintptr_t read_flags() noexcept {
    uintptr_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
    return flags;
}

inline uintptr_t read_directory() noexcept {
    uintptr_t value;
    asm volatile("mov %%cr3, %0" : "=r"(value));
    return value & CpuLocal::DirectoryMask;
}

// BSP-only preparation. All resources are static and remain valid for
// the entire boot, including after a failed or incomplete startup.
inline bool prepare(const CpuRuntime::Table& table, uintptr_t directory) noexcept {
    if (gate.state() != WorkState::Uninitialized || !table.initialized() ||
        !table.count() || table.count() > CpuRuntime::MaxRuntimeCpus ||
        table.online_count() != 1 || table.parked_count() ||
        table.startup_uncertain_count()) return false;
    if (!CpuLocal::Context::valid_directory(directory) || read_directory() != directory) return false;
    const auto identity = CpuLocal::current_identity();
    const auto* bsp = table.get(0);
    if (!bsp || !identity.valid || identity.id != bsp->apic_id) return false;
    for (uint32_t id = 0; id < table.count(); ++id) {
        const auto* entry = table.get(id);
        if (!entry || entry->logical_id != id || entry->apic_id >= 255u ||
            !local_storage.slot(id)->prepare(id, entry->apic_id, directory)) return false;
    }
    for (uint32_t id = 0; id < table.count(); ++id)
        if (!local_storage.slot(id)->publish()) return false;
    if (!StackAcceptance::prepare(table, directory) ||
        !MigrationAcceptance::prepare(table, directory) ||
        !FpuAcceptance::prepare(table, directory) ||
        !FpuMigrationAcceptance::prepare(table, directory) ||
        !UserAcceptance::prepare(table, directory) ||
        !UserMigrationAcceptance::prepare(table, directory) ||
        !UserPreemptAcceptance::prepare(table, directory) ||
        !UserFpuPreemptAcceptance::prepare(table, directory) ||
        !AllocatorAcceptance::prepare(table, directory) ||
        !VmmAcceptance::prepare(table, directory) ||
        !ManagerBoundaryAcceptance::prepare(table, directory) ||
        !Process::RestrictedDispatch64::prepare(table, directory)) return false;
    if (!gate.initialize((1u << table.count()) - 1u)) return false;
    return gate.arrive(0);
}

// A bounded polling lock path is used for acceptance so a failed CPU
// holding a test lock cannot indefinitely stall the BSP. No forced unlock.
inline bool bounded_lock(Sync::SpinLock& lock) noexcept {
    for (uint32_t spin = 0; spin < WorkerPollLimit; ++spin) {
        if (gate.state() != WorkState::Running) return false;
        if (lock.try_lock()) return true;
        Sync::cpu_relax();
    }
    return false;
}

inline bool verify_irq_guard(bool original_if) noexcept {
    Sync::SpinLock private_lock;
    Sync::SpinLock nested_lock;
    bool valid = true;
    {
        Sync::IrqSpinGuard outer(private_lock);
        if (read_flags() & InterruptFlag) valid = false;
        {
            Sync::IrqSpinGuard inner(nested_lock);
            if (read_flags() & InterruptFlag) valid = false;
        }
        if (read_flags() & InterruptFlag) valid = false;
    }
    return valid && bool(read_flags() & InterruptFlag) == original_if;
}

// Each participant executes this function once on its own CPU and stack.
// Shared counters and gate use explicit synchronization. Later acceptance
// stages exercise production PMM, Heap and VMM under their own locks.
// Do not invoke the BSP-owned production scheduler or logging from APs.
inline bool execute(uint32_t id, X86::SchedulerReturn64::StackRange scheduler_stack,
                    CpuRuntime::PrivateResources* resource = nullptr) noexcept {
    if ((id != 0) != (resource != nullptr)) return false;
    if (!gate.permitted(id)) return false;
    auto* context = CpuLocal::current(local_storage);
    if (!context || context != local_storage.slot(id)) return false;
    CpuLocal::ContextSnapshot snapshot{};
    if (!context->snapshot(snapshot) || snapshot.logical_id != id ||
        snapshot.directory != read_directory() || snapshot.current_context != 0) return false;
    const bool initial_if = (read_flags() & InterruptFlag) != 0;
    if (initial_if != (id == 0)) return false;
    if (!verify_irq_guard(initial_if)) return false;
    auto& result = results[id];
    result.logical_id = id;
    result.apic_id = snapshot.apic_id;
    result.initial_if = initial_if;
    result.directory = snapshot.directory;
    result.irq_restore_verified = true;
    const uintptr_t marker = reinterpret_cast<uintptr_t>(&result);
    if (!context->set_current(snapshot.directory, marker)) return false;
    if (!context->snapshot(snapshot) || snapshot.current_context != marker) return false;
    result.context_verified = true;

    for (uint32_t n = 0; n < WorkerIterations; ++n) {
        if (!gate.permitted(id)) return false;
        const auto flags = X86::save_and_disable_interrupts();
        if (!context->locks().record_acquire(Sync::LockRank::AddressSpace, &shared_lock)) {
            X86::restore_interrupts(flags);
            return false;
        }
        if (!bounded_lock(shared_lock)) {
            context->locks().record_release(&shared_lock);
            X86::restore_interrupts(flags);
            return false;
        }
        bool valid = occupants.exchange_acq_rel(1) == 0;
        bool nested = context->locks().record_acquire(Sync::LockRank::PhysicalMemory, &inner_lock);
        if (nested) {
            if (bounded_lock(inner_lock)) {
                ++protected_counter;
                inner_lock.unlock();
            } else valid = false;
            if (!context->locks().record_release(&inner_lock)) valid = false;
        } else valid = false;
        if (occupants.exchange_acq_rel(0) != 1) valid = false;
        shared_lock.unlock();
        if (!context->locks().record_release(&shared_lock)) valid = false;
        X86::restore_interrupts(flags);
        if (!valid || bool(read_flags() & InterruptFlag) != initial_if) return false;
        atomic_counter.fetch_add_relaxed(1);
        ++result.iterations;
    }
    if (!context->set_current(snapshot.directory, 0) || !context->locks().empty()) return false;
    if (!StackAcceptance::execute(id, scheduler_stack)) return false;
    if (!MigrationAcceptance::execute(id, scheduler_stack, gate)) return false;
    if (!FpuAcceptance::execute(id)) return false;
    if (!FpuMigrationAcceptance::execute(id, scheduler_stack, gate)) return false;
    if (id && !UserAcceptance::execute(id, scheduler_stack, *resource, gate)) return false;
    if (id && !UserMigrationAcceptance::execute(id, scheduler_stack, *resource, gate)) return false;
    if (id && !UserPreemptAcceptance::execute(id, scheduler_stack, *resource, gate)) return false;
    if (id && !UserFpuPreemptAcceptance::execute(id, scheduler_stack, *resource, gate)) return false;
    if (!AllocatorAcceptance::execute(id, gate)) return false;
    if (!VmmAcceptance::execute(id, gate)) return false;
    if (!ManagerBoundaryAcceptance::execute(id, gate)) return false;
    if (id) {
        if (!Process::RestrictedDispatch64::execute(id, scheduler_stack, *resource)) return false;
    } else if (!Process::RestrictedDispatch64::exercise_registry_concurrent()) return false;
    if (bool(read_flags() & InterruptFlag) != initial_if || read_directory() != snapshot.directory) return false;
    return gate.complete(id);
}

// AP-only entry after private descriptors have been activated. IF remains
// clear throughout this stage. Runtime IPI gates are not enabled yet.
inline void wait_and_execute(uint32_t id, X86::SchedulerReturn64::StackRange scheduler_stack,
                             CpuRuntime::PrivateResources& resource) noexcept {
    if (!id || !gate.arrive(id)) {
        gate.fail(id);
        return;
    }
    for (uint32_t spin = 0; spin < WorkerPollLimit; ++spin) {
        const auto state = gate.state();
        if (state == WorkState::Aborted || state == WorkState::Completed) return;
        if (state == WorkState::Running) {
            if (!execute(id, scheduler_stack, &resource)) gate.fail(id);
            return;
        }
        Sync::cpu_relax();
    }
    gate.fail(id);
}

// BSP calls this only after all AP startup handshakes have succeeded.
inline bool execute_all(uint32_t count) noexcept {
    if (!count || count > CpuRuntime::MaxRuntimeCpus) return false;
    const uint32_t expected_mask = (1u << count) - 1u;
    if (gate.targets() != expected_mask) return false;
    uint32_t spin = 0;
    while (gate.arrived() != expected_mask && spin < WorkerPollLimit) {
        if (gate.state() != WorkState::Waiting) return false;
        ++spin;
        Sync::cpu_relax();
    }
    if (gate.arrived() != expected_mask ||
        !Process::RestrictedDispatch64::authorize_arrived(gate.arrived()) || !gate.start()) {
        gate.abort();
        return false;
    }
    const X86::SchedulerReturn64::StackRange bsp_stack{
        reinterpret_cast<uintptr_t>(stack_bottom), reinterpret_cast<uintptr_t>(stack_top)};
    if (!execute(0, bsp_stack)) {
        gate.fail(0);
        return false;
    }
    for (spin = 0; spin < WorkerPollLimit; ++spin) {
        if (gate.state() != WorkState::Running) return false;
        if (gate.completed() == expected_mask) break;
        Sync::cpu_relax();
    }
    if (gate.completed() != expected_mask || !gate.finish()) {
        gate.abort();
        return false;
    }
    if (!Process::RestrictedDispatch64::revoke_completed(gate.completed())) return false;
    const uint64_t expected = uint64_t(count) * WorkerIterations;
    if (atomic_counter.load_acquire() != expected || protected_counter != expected ||
        occupants.load_acquire() != 0) return false;
    for (uint32_t id = 0; id < count; ++id) {
        const auto& result = results[id];
        if (result.logical_id != id || !local_storage.slot(id)->matches(id, result.apic_id) ||
            result.iterations != WorkerIterations || result.initial_if != (id == 0) ||
            !result.irq_restore_verified || !result.context_verified ||
            result.directory != read_directory()) return false;
    }
    return StackAcceptance::verify(count) && MigrationAcceptance::verify(count) &&
           FpuAcceptance::verify(count) && FpuMigrationAcceptance::verify(count) &&
           AllocatorAcceptance::verify(count) &&
           VmmAcceptance::verify(count) &&
           ManagerBoundaryAcceptance::verify(count) &&
           Process::RestrictedDispatch64::verify_and_reclaim(count) &&
           UserAcceptance::verify_and_reclaim(count) &&
           UserMigrationAcceptance::verify_and_reclaim(count) &&
           UserPreemptAcceptance::verify_and_reclaim(count) &&
           UserFpuPreemptAcceptance::verify_and_reclaim(count);
}

}
#endif
