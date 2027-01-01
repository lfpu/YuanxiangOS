#ifndef YUANXIANGOS_PLATFORM_SMP_SCHEDULER_STACK_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_SCHEDULER_STACK_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error Scheduler stack execution is acceptance-only
#endif

#include "../arch/x86/scheduler_return64.h"
#include "../arch/x86/interrupt_state.h"
#include "../memory/virtual_memory.h"
#include "cpu_local_access64.h"

extern "C" uint64_t scheduler_stack_call64(uintptr_t stack_top,
    uint64_t (*entry)(void*, uintptr_t), void* argument);

namespace YuanxiangOS::Platform::SmpFixture::StackAcceptance {

namespace S = Process::Smp;
namespace R = X86::SchedulerReturn64;
constexpr uint32_t StackBytes = 16384;
constexpr uint32_t Iterations = 1000;
constexpr uint64_t Canary = 0x475241504853544BULL;
constexpr uint64_t Success = 0x4752415048524554ULL;

struct alignas(64) Worker {
    R::Context context;
    R::StackRange scheduler_stack{};
    S::DispatchTicket ticket{};
    uintptr_t directory = 0;
    uintptr_t caller_rsp = 0;
    uint32_t logical_id = 0;
    uint32_t apic_id = 0;
    uint32_t completed = 0;
    alignas(4096) uint64_t stack[StackBytes / sizeof(uint64_t)]{};
};

inline Worker workers[S::CpuCapacity];
inline S::Scheduler scheduler;
inline S::TaskHandle tasks[S::CpuCapacity]{};
inline uint32_t participants = 0;

inline uintptr_t read_rsp() noexcept {
    uintptr_t value;
    asm volatile("mov %%rsp, %0" : "=r"(value) :: "memory");
    return value;
}

inline uintptr_t read_cr3() noexcept {
    uintptr_t value;
    asm volatile("mov %%cr3, %0" : "=r"(value) :: "memory");
    return value;
}

inline bool interrupts_disabled() noexcept {
    uintptr_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
    return !(flags & (1u << 9));
}

inline R::StackRange task_stack(Worker& worker) noexcept {
    const uintptr_t base = reinterpret_cast<uintptr_t>(worker.stack);
    return {base, base + StackBytes};
}

inline bool owner_matches(const Worker& worker) noexcept {
    const auto identity = CpuLocal::current_identity();
    return identity.valid && identity.id == worker.apic_id;
}

// BSP before releasing the existing SMP work gate. All storage remains
// allocated throughout this boot. No AP invokes the ordinary allocator.
inline bool prepare(const CpuRuntime::Table& table, uintptr_t directory) noexcept {
    if (participants || !table.count() || table.count() > S::CpuCapacity ||
        read_cr3() != directory) return false;
    const uint32_t mask = (1u << table.count()) - 1u;
    if (!scheduler.initialize(mask)) return false;
    for (uint32_t id = 0; id < table.count(); ++id) {
        const auto* entry = table.get(id);
        if (!entry || entry->logical_id != id) return false;
        auto& worker = workers[id];
        worker.logical_id = id;
        worker.apic_id = entry->apic_id;
        worker.directory = directory;
        const auto range = task_stack(worker);
        if (!R::valid_stack(range)) return false;
        for (uintptr_t page = range.bottom; page < range.top; page += 4096) {
            const auto mapping = Memory::VirtualMemory::translate(directory, page);
            if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != page) return false;
        }
        for (uint32_t n = 0; n < 8; ++n) worker.stack[n] = Canary;
        if (!scheduler.create(id, 1u << id, tasks[id])) return false;
    }
    participants = table.count();
    return true;
}

inline uint64_t execute_on_stack(void* argument, uintptr_t suspended_rsp) noexcept {
    auto& worker = *static_cast<Worker*>(argument);
    const auto range = task_stack(worker);
    const uintptr_t rsp = read_rsp();
    if (!owner_matches(worker) || !interrupts_disabled() || read_cr3() != worker.directory ||
        rsp < range.bottom + 64 || rsp >= range.top || suspended_rsp > worker.caller_rsp) return 0;
    if (!worker.context.arm(worker.logical_id, worker.ticket, worker.directory,
                            range, suspended_rsp, true)) return 0;
    volatile uint64_t scratch[16];
    for (uint32_t n = 0; n < 16; ++n) scratch[n] = worker.ticket.generation ^ (Canary + n);
    for (uint32_t n = 0; n < 16; ++n)
        if (scratch[n] != (worker.ticket.generation ^ (Canary + n))) return 0;
    const auto action = worker.completed + 1 == Iterations ? S::StopAction::Terminal : S::StopAction::Ready;
    if (!scheduler.begin_stop(worker.ticket, action)) return 0;
    uintptr_t destination = 0;
    if (!worker.context.begin_return(worker.logical_id, worker.ticket, worker.directory,
                                     read_rsp(), true, destination) || destination != suspended_rsp) return 0;
    return Success;
}

// Owner CPU only. The explicit scheduler range is the previously verified
// BSP bootstrap stack or the AP's private published startup stack.
inline bool execute(uint32_t id, R::StackRange scheduler_range) noexcept {
    if (id >= participants) return false;
    auto& worker = workers[id];
    if (!owner_matches(worker) || read_cr3() != worker.directory ||
        !R::disjoint(scheduler_range, task_stack(worker)) ||
        !worker.context.prepare(id, scheduler_range)) return false;
    worker.scheduler_stack = scheduler_range;
    for (uint32_t n = 0; n < Iterations; ++n) {
        const auto flags = X86::save_and_disable_interrupts();
        bool ok = scheduler.claim(id, worker.ticket) && S::same_task(worker.ticket.task, tasks[id]);
        if (ok) {
            worker.caller_rsp = read_rsp();
            const auto result = scheduler_stack_call64(task_stack(worker).top, execute_on_stack, &worker);
            ok = result == Success && read_rsp() == worker.caller_rsp &&
                 read_cr3() == worker.directory && interrupts_disabled() && owner_matches(worker) &&
                 worker.context.complete_return(id, worker.ticket, read_rsp(), true);
        }
        for (uint32_t i = 0; i < 8; ++i) if (worker.stack[i] != Canary) ok = false;
        S::WaitTicket wait{};
        if (ok) ok = scheduler.complete_stop(worker.ticket, wait);
        if (ok) ++worker.completed;
        X86::restore_interrupts(flags);
        if (!ok) return false;
    }
    return true;
}

// BSP only, after the existing work gate confirms all CPU results.
inline bool verify(uint32_t count) noexcept {
    if (count != participants) return false;
    for (uint32_t id = 0; id < count; ++id) {
        S::TaskSnapshot snapshot{};
        S::TaskHandle active{};
        const auto& worker = workers[id];
        if (worker.completed != Iterations || worker.context.active() ||
            scheduler.current(id, active) || scheduler.queued(id) ||
            !scheduler.inspect(tasks[id], snapshot) || snapshot.state != S::TaskState::Terminal ||
            snapshot.cpu != S::NoCpu || snapshot.dispatch_generation != Iterations) return false;
    }
    for (uint32_t id = 0; id < count; ++id)
        if (!scheduler.retire(tasks[id])) return false;
    return true;
}

}
#endif
