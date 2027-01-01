#ifndef YUANXIANGOS_PLATFORM_SMP_SCHEDULER_MIGRATION_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_SCHEDULER_MIGRATION_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error Scheduler migration is acceptance-only
#endif

#include "smp_scheduler_stack_fixture.h"
#include "smp_work_gate.h"
#include "cpu_runtime_table.h"
#include "../arch/x86/scheduler_context64.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Platform::SmpFixture::MigrationAcceptance {
namespace S = Process::Smp;
namespace C = X86::SchedulerContext64;
namespace R = X86::SchedulerReturn64;
namespace A = StackAcceptance;
constexpr uint32_t StackBytes = 16384;
constexpr uint32_t RoundsPerCpu = 1000;
constexpr uint32_t PollLimit = 100000000u;
constexpr uint64_t Canary = 0x47524150484D4947ULL;
constexpr uint64_t Seed = 0x123456789ABCDEF0ULL;

struct alignas(64) Cpu {
    uintptr_t saved_rsp = 0;
    R::StackRange scheduler_range{};
    uint32_t apic_id = 0;
    uint32_t dispatches = 0;
};
struct alignas(4096) Task {
    uint64_t stack[StackBytes / sizeof(uint64_t)]{};
    uintptr_t saved_rsp = 0;
    uintptr_t* return_rsp = nullptr;
    S::DispatchTicket ticket{};
    uint64_t checksum = Seed;
    uint32_t visits[S::CpuCapacity]{};
    uint32_t progress = 0;
    uint32_t entries = 0;
    bool finished = false;
};

inline Task task;
inline Cpu cpus[S::CpuCapacity];
inline S::Scheduler scheduler;
inline S::TaskHandle handle{};
inline Sync::AtomicU32 turn;
inline Sync::AtomicU32 occupants;
inline Sync::AtomicU32 done;
inline Sync::AtomicU32 failed;
inline uint32_t participants = 0;
inline uintptr_t directory = 0;

inline R::StackRange range() noexcept {
    const auto bottom = reinterpret_cast<uintptr_t>(task.stack);
    return {bottom, bottom + StackBytes};
}
inline uint64_t advance(uint64_t value) noexcept {
    return value * 6364136223846793005ULL + 1442695040888963407ULL;
}
inline bool owner_matches(uint32_t id) noexcept {
    const auto identity = CpuLocal::current_identity();
    return id < participants && identity.valid && identity.id == cpus[id].apic_id &&
           A::read_cr3() == directory && A::interrupts_disabled();
}
inline bool on_task_stack() noexcept {
    const auto rsp = A::read_rsp();
    const auto bounds = range();
    return rsp >= bounds.bottom + 64 && rsp < bounds.top;
}
inline void entry(void* argument);

// BSP only. Static task resources survive both success and failure.
inline bool prepare(const CpuRuntime::Table& table, uintptr_t root) noexcept {
    if (participants || !table.count() || table.count() > S::CpuCapacity ||
        A::read_cr3() != root) return false;
    const auto bounds = range();
    if (!R::valid_stack(bounds)) return false;
    for (uintptr_t page = bounds.bottom; page < bounds.top; page += 4096) {
        const auto mapping = Memory::VirtualMemory::translate(root, page);
        if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != page) return false;
    }
    if (!Memory::VirtualMemory::supervisor_executable(root, reinterpret_cast<uintptr_t>(&entry)) ||
        !Memory::VirtualMemory::supervisor_executable(root, reinterpret_cast<uintptr_t>(&scheduler_context_entry64)) ||
        !Memory::VirtualMemory::supervisor_executable(root, reinterpret_cast<uintptr_t>(&scheduler_context_switch64))) return false;
    for (uint32_t id = 0; id < table.count(); ++id) {
        const auto* item = table.get(id);
        if (!item || item->logical_id != id) return false;
        cpus[id].apic_id = item->apic_id;
    }
    const uint32_t mask = (1u << table.count()) - 1u;
    if (!scheduler.initialize(mask) || !scheduler.create(0, mask, handle)) return false;
    for (uint32_t i = 0; i < 8; ++i) task.stack[i] = Canary;
    if (!C::initialize(bounds, entry, &task, task.saved_rsp)) return false;
    directory = root;
    participants = table.count();
    return true;
}

// Failure is irreversible. Never publish a suspended context as reusable
// when its source CPU has not safely returned to its scheduler stack.
[[noreturn]] inline void fail_task() noexcept {
    failed.store_release(1);
    for (;;) asm volatile("cli; hlt" ::: "memory");
}

__attribute__((noinline)) inline void yield(S::StopAction action) noexcept {
    const uint32_t id = task.ticket.cpu;
    if (!owner_matches(id) || !on_task_stack() ||
        task.return_rsp != &cpus[id].saved_rsp ||
        !C::valid_frame(cpus[id].scheduler_range, *task.return_rsp) ||
        !scheduler.begin_stop(task.ticket, action) ||
        scheduler.migrate(handle, (id + 1) % participants)) fail_task();
    scheduler_context_switch64(&task.saved_rsp, *task.return_rsp);
    // No former CPU's local reference or return pointer may be reused here.
    if (!owner_matches(task.ticket.cpu) || !on_task_stack() ||
        occupants.load_acquire() != 1) fail_task();
}

__attribute__((noinline)) inline void nested(uint32_t depth) noexcept {
    volatile uint64_t local[16];
    for (uint32_t i = 0; i < 16; ++i) local[i] = Seed ^ (uint64_t(depth) << 32) ^ i;
    const uintptr_t original_rsp = A::read_rsp();
    if (depth) nested(depth - 1);
    else {
        uint64_t checksum = Seed;
        for (uint32_t step = 0; step < participants * RoundsPerCpu; ++step) {
            const uint32_t id = step % participants;
            if (failed.load_acquire() || !owner_matches(id) || task.ticket.cpu != id ||
                task.ticket.generation != uint64_t(step) + 1 || occupants.load_acquire() != 1)
                fail_task();
            ++task.visits[id];
            checksum = advance(checksum);
            task.checksum = checksum;
            ++task.progress;
            yield(S::StopAction::Ready);
            if (A::read_rsp() != original_rsp || checksum != task.checksum ||
                task.ticket.cpu != (step + 1) % participants ||
                task.ticket.generation != uint64_t(step) + 2) fail_task();
            for (uint32_t i = 0; i < 16; ++i)
                if (local[i] != (Seed ^ i)) fail_task();
        }
    }
    if (A::read_rsp() != original_rsp) fail_task();
    for (uint32_t i = 0; i < 16; ++i)
        if (local[i] != (Seed ^ (uint64_t(depth) << 32) ^ i)) fail_task();
}

inline void entry(void* argument) {
    if (argument != &task || ++task.entries != 1 || !on_task_stack()) fail_task();
    nested(5);
    task.finished = true;
    yield(S::StopAction::Terminal);
    fail_task();
}
// Each CPU owns its return context. The rotating release/acquire turn
// transfers task storage ownership only after the previous CPU has left it.
inline bool execute(uint32_t id, R::StackRange scheduler_range, const WorkGate& gate) noexcept {
    if (id >= participants || !R::valid_stack(scheduler_range) ||
        !R::disjoint(scheduler_range, range())) return false;
    auto& cpu = cpus[id];
    cpu.scheduler_range = scheduler_range;
    const auto iterations = participants * RoundsPerCpu;
    uint32_t idle = 0;
    while (!done.load_acquire()) {
        if (failed.load_acquire() || !gate.permitted(id)) return false;
        if (turn.load_acquire() != id) {
            if (++idle >= PollLimit) { failed.store_release(1); return false; }
            Sync::cpu_relax();
            continue;
        }
        idle = 0;
        if (done.load_acquire()) break;
        const auto flags = X86::save_and_disable_interrupts();
        S::DispatchTicket ticket{};
        const uintptr_t original_rsp = A::read_rsp();
        bool ok = owner_matches(id) && original_rsp >= scheduler_range.bottom + 64 &&
                  original_rsp < scheduler_range.top && C::valid_frame(range(), task.saved_rsp) &&
                  scheduler.claim(id, ticket) && S::same_task(ticket.task, handle) &&
                  occupants.exchange_acq_rel(1) == 0;
        if (ok) {
            task.ticket = ticket;
            task.return_rsp = &cpu.saved_rsp;
            scheduler_context_switch64(&cpu.saved_rsp, task.saved_rsp);
            ok = owner_matches(id) && A::read_rsp() == original_rsp &&
                 C::valid_frame(range(), task.saved_rsp) && task.entries == 1;
        }
        if (!ok) {
            failed.store_release(1);
            X86::restore_interrupts(flags);
            return false;
        }
        ++cpu.dispatches;
        for (uint32_t i = 0; i < 8; ++i) if (task.stack[i] != Canary) ok = false;
        S::TaskSnapshot snapshot{};
        const uint32_t destination = (id + 1) % participants;
        ok = ok && scheduler.inspect(handle, snapshot) && snapshot.state == S::TaskState::Stopping &&
             snapshot.cpu == id && !scheduler.migrate(handle, destination);
        const bool terminal = task.finished;
        task.return_rsp = nullptr;
        task.ticket = {};
        ok = ok && occupants.exchange_acq_rel(0) == 1;
        S::WaitTicket wait{};
        if (ok) ok = scheduler.complete_stop(ticket, wait) && !scheduler.complete_stop(ticket, wait);
        if (ok && terminal) {
            ok = task.progress == iterations && scheduler.inspect(handle, snapshot) &&
                 snapshot.state == S::TaskState::Terminal && snapshot.cpu == S::NoCpu &&
                 !scheduler.migrate(handle, destination);
        } else if (ok && participants > 1) {
            ok = scheduler.migrate(handle, destination);
        }
        if (!ok) failed.store_release(1);
        X86::restore_interrupts(flags);
        if (!ok) return false;
        // No more task-storage access by the source CPU after publication.
        if (terminal) done.store_release(1);
        else turn.store_release(destination);
    }
    return !failed.load_acquire() && cpu.dispatches == RoundsPerCpu + (id == 0 ? 1u : 0u);
}

// BSP only, after all participants have published successful completion.
inline bool verify(uint32_t count) noexcept {
    if (!count || count != participants || failed.load_acquire() || !done.load_acquire() ||
        occupants.load_acquire() || !task.finished || task.entries != 1 ||
        task.progress != count * RoundsPerCpu || task.return_rsp) return false;
    uint64_t expected = Seed;
    for (uint32_t i = 0; i < task.progress; ++i) expected = advance(expected);
    if (task.checksum != expected || !C::valid_frame(range(), task.saved_rsp)) return false;
    for (uint32_t i = 0; i < 8; ++i) if (task.stack[i] != Canary) return false;
    for (uint32_t id = 0; id < count; ++id) {
        S::TaskHandle active{};
        if (task.visits[id] != RoundsPerCpu ||
            cpus[id].dispatches != RoundsPerCpu + (id == 0 ? 1u : 0u) ||
            scheduler.current(id, active) || scheduler.queued(id)) return false;
    }
    S::TaskSnapshot snapshot{};
    return scheduler.inspect(handle, snapshot) && snapshot.state == S::TaskState::Terminal &&
           snapshot.cpu == S::NoCpu && snapshot.dispatch_generation == uint64_t(task.progress) + 1 &&
           scheduler.retire(handle) && !scheduler.inspect(handle, snapshot);
}

}
#endif
