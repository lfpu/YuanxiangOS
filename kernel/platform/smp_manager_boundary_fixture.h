#ifndef YUANXIANGOS_PLATFORM_SMP_MANAGER_BOUNDARY_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_MANAGER_BOUNDARY_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error Manager boundary acceptance is fixture-only
#endif

#include "cpu_local_access64.h"
#include "smp_work_gate.h"
#include "../process/process.h"
#include "../memory/virtual_memory.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Platform::SmpFixture::ManagerBoundaryAcceptance {
namespace P = Process;
namespace M = Memory;
inline Sync::AtomicU32 verified;
inline Sync::AtomicU32 failed;
inline uint32_t participants = 0;
inline uint32_t apic_ids[CpuRuntime::MaxRuntimeCpus]{};
inline uintptr_t directory = 0;

inline bool prepare(const CpuRuntime::Table& table, uintptr_t root) noexcept {
    if (participants || !table.count() || table.count() > CpuRuntime::MaxRuntimeCpus ||
        M::VirtualMemory::active_directory() != root || !P::Manager::ready() ||
        P::Manager::current_pid()) return false;
    for (uint32_t id=0; id<table.count(); ++id) {
        const auto* entry = table.get(id);
        if (!entry || entry->logical_id != id) return false;
        apic_ids[id] = entry->apic_id;
    }
    participants = table.count();
    directory = root;
    return true;
}

inline bool fail() noexcept {
    failed.store_release(1);
    return false;
}

inline bool execute(uint32_t id, const WorkGate& gate) noexcept {
    if (id >= participants || !gate.permitted(id)) return fail();
    const auto identity = CpuLocal::current_identity();
    if (!identity.valid || identity.id != apic_ids[id] ||
        M::VirtualMemory::active_directory() != directory) return fail();
    uintptr_t before, after;
    asm volatile("pushfq; popq %0" : "=r"(before) :: "memory");
    if (!id) {
        if (!P::Manager::ready() || P::Manager::current_pid()) return fail();
    } else {
        // These calls deliberately target valid API entry points from a
        // real unauthorized CPU. Arguments alone must not be the reason
        // for rejecting initialization, creation or dispatch.
        static const uint8_t code[] = {0x31,0xc0,0xcd,0x80,0xeb,0xfe};
        P::ProcessInfo info{};
        info.pid = 0x12345678u;
        if (P::Manager::initialize() || P::Manager::ready() ||
            P::Manager::current_pid() || P::Manager::dispatch_one() ||
            P::Manager::create_test_process(code, sizeof(code)) ||
            P::Manager::inspect(1, info) || info.pid != 0x12345678u ||
            P::Manager::authorize_legacy_fpu(1) ||
            P::Manager::terminate(1, 0) || P::Manager::reap(1) ||
            P::Manager::self_test()) return fail();
        // Synthetic user frame exercises only unauthorized entry rejection;
        // it is never used as a hardware return frame.
        Registers frame{};
        frame.cs = 0x1b;
        frame.rax = 0x1122334455667788ULL;
        if (P::Manager::handle_control_call(&frame) ||
            frame.rax != 0x1122334455667788ULL ||
            P::Manager::handle_timer(&frame) ||
            P::Manager::handle_input_preemption(&frame) ||
            P::Manager::handle_user_fault(&frame)) return fail();
    }
    asm volatile("pushfq; popq %0" : "=r"(after) :: "memory");
    if ((before & 0x200u) != (after & 0x200u) ||
        M::VirtualMemory::active_directory() != directory ||
        !gate.permitted(id)) return fail();
    verified.fetch_or_acq_rel(1u << id);
    return true;
}

inline bool verify(uint32_t count) noexcept {
    return count && count == participants && !failed.load_acquire() &&
           verified.load_acquire() == ((1u << count)-1u) &&
           P::Manager::ready() && !P::Manager::current_pid() &&
           M::VirtualMemory::active_directory() == directory;
}

}
#endif
