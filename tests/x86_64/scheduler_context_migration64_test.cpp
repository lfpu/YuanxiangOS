#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <atomic>
#include "../../kernel/arch/x86/scheduler_context64.h"
#include "../../kernel/process/smp_scheduler.h"

namespace C = YuanxiangOS::X86::SchedulerContext64;
namespace S = YuanxiangOS::Process::Smp;
namespace {
constexpr uint32_t CpuCount = 8;
constexpr uint32_t Iterations = 80000;
constexpr uint32_t StackBytes = 16384;
constexpr uint64_t Canary = 0x47524150484D4947ULL;
constexpr uint64_t Seed = 0x123456789ABCDEF0ULL;

struct alignas(64) Task {
    alignas(16) uint64_t stack[StackBytes / sizeof(uint64_t)]{};
    uintptr_t saved_rsp = 0;
    uintptr_t* scheduler_rsp = nullptr;
    S::DispatchTicket ticket{};
    uint64_t result = Seed;
    uint32_t progress = 0;
    uint32_t entries = 0;
    uint32_t visits[CpuCount]{};
    bool finished = false;
};

Task task;
S::Scheduler scheduler;
S::TaskHandle handle{};
struct alignas(64) Cpu {
    uintptr_t saved_rsp = 0;
    uint32_t dispatches = 0;
};
Cpu cpus[CpuCount];
std::atomic<uint32_t> turn{0};
std::atomic<uint32_t> occupants{0};
std::atomic<uint32_t> migrations{0};
std::atomic<bool> done{false};

uintptr_t read_rsp() {
    uintptr_t value;
    asm volatile("mov %%rsp, %0" : "=r"(value) :: "memory");
    return value;
}

C::StackRange range() {
    const auto bottom = reinterpret_cast<uintptr_t>(task.stack);
    return {bottom, bottom + StackBytes};
}

uint64_t advance(uint64_t value) {
    return value * 6364136223846793005ULL + 1442695040888963407ULL;
}

// Reload the current dispatch ticket and return stack on every yield.
// A suspended frame must never retain its former CPU's scheduler RSP.
__attribute__((noinline)) void yield(S::StopAction action) {
    const uint32_t owner = task.ticket.cpu;
    assert(owner < CpuCount);
    assert(task.scheduler_rsp == &cpus[owner].saved_rsp);
    assert(scheduler.begin_stop(task.ticket, action));
    assert(!scheduler.migrate(handle, (owner + 1) % CpuCount));
    scheduler_context_switch64(&task.saved_rsp, *task.scheduler_rsp);
}

__attribute__((noinline)) void nested(uint32_t depth) {
    volatile uint64_t local[16];
    for (uint32_t i = 0; i < 16; ++i) local[i] = Seed ^ (uint64_t(depth) << 32) ^ i;
    const uintptr_t original_rsp = read_rsp();
    if (depth) {
        nested(depth - 1);
    } else {
        uint64_t accumulator = Seed;
        for (uint32_t step = 0; step < Iterations; ++step) {
            const uint32_t owner = task.ticket.cpu;
            assert(owner == step % CpuCount);
            assert(task.ticket.generation == uint64_t(step) + 1);
            assert(occupants.load(std::memory_order_relaxed) == 1);
            ++task.visits[owner];
            accumulator = advance(accumulator);
            task.result = accumulator;
            ++task.progress;
            yield(S::StopAction::Ready);
            assert(read_rsp() == original_rsp);
            assert(task.result == accumulator);
            assert(task.ticket.cpu == (step + 1) % CpuCount);
            assert(task.ticket.generation == uint64_t(step) + 2);
            for (uint32_t i = 0; i < 16; ++i) assert(local[i] == (Seed ^ i));
        }
    }
    assert(read_rsp() == original_rsp);
    for (uint32_t i = 0; i < 16; ++i)
        assert(local[i] == (Seed ^ (uint64_t(depth) << 32) ^ i));
}

void entry(void* argument) {
    assert(argument == &task);
    assert(++task.entries == 1);
    assert(read_rsp() >= range().bottom + 64 && read_rsp() < range().top);
    nested(5);
    task.finished = true;
    yield(S::StopAction::Terminal);
    __builtin_trap();
}

void run_cpu(uint32_t id) {
    auto& cpu = cpus[id];
    while (!done.load(std::memory_order_acquire)) {
        if (turn.load(std::memory_order_acquire) != id) {
            std::this_thread::yield();
            continue;
        }
        if (done.load(std::memory_order_acquire)) break;
        S::DispatchTicket ticket{};
        assert(scheduler.claim(id, ticket));
        assert(S::same_task(ticket.task, handle));
        assert(occupants.exchange(1, std::memory_order_acq_rel) == 0);
        assert(C::valid_frame(range(), task.saved_rsp));
        task.ticket = ticket;
        task.scheduler_rsp = &cpu.saved_rsp;
        const auto original_rsp = read_rsp();
        scheduler_context_switch64(&cpu.saved_rsp, task.saved_rsp);
        assert(read_rsp() == original_rsp);
        assert(C::valid_frame(range(), task.saved_rsp));
        assert(task.entries == 1);
        ++cpu.dispatches;
        for (uint32_t i = 0; i < 8; ++i) assert(task.stack[i] == Canary);
        S::TaskSnapshot snapshot{};
        assert(scheduler.inspect(handle, snapshot));
        assert(snapshot.state == S::TaskState::Stopping && snapshot.cpu == id);
        const uint32_t destination = (id + 1) % CpuCount;
        assert(!scheduler.migrate(handle, destination));
        const bool terminal = task.finished;
        task.scheduler_rsp = nullptr;
        task.ticket = {};
        assert(occupants.exchange(0, std::memory_order_acq_rel) == 1);
        S::WaitTicket wait{};
        assert(scheduler.complete_stop(ticket, wait));
        assert(!scheduler.complete_stop(ticket, wait));
        if (terminal) {
            assert(scheduler.inspect(handle, snapshot));
            assert(snapshot.state == S::TaskState::Terminal && snapshot.cpu == S::NoCpu);
            assert(!scheduler.migrate(handle, destination));
            done.store(true, std::memory_order_release);
            break;
        }
        assert(scheduler.migrate(handle, destination));
        migrations.fetch_add(1, std::memory_order_relaxed);
        // Publish only after all source CPU accesses to task storage end.
        turn.store(destination, std::memory_order_release);
    }
}
}

int main() {
    assert(scheduler.initialize((1u << CpuCount) - 1));
    assert(scheduler.create(0, (1u << CpuCount) - 1, handle));
    for (uint32_t i = 0; i < 8; ++i) task.stack[i] = Canary;
    assert(C::initialize(range(), entry, &task, task.saved_rsp));
    std::thread threads[CpuCount];
    for (uint32_t id = 0; id < CpuCount; ++id) threads[id] = std::thread(run_cpu, id);
    for (auto& thread : threads) thread.join();
    assert(done.load() && occupants.load() == 0 && migrations.load() == Iterations);
    assert(task.finished && task.entries == 1 && task.progress == Iterations);
    uint64_t expected = Seed;
    for (uint32_t i = 0; i < Iterations; ++i) expected = advance(expected);
    assert(task.result == expected);
    for (uint32_t id = 0; id < CpuCount; ++id) {
        assert(task.visits[id] == Iterations / CpuCount);
        assert(cpus[id].dispatches == Iterations / CpuCount + (id == 0 ? 1 : 0));
        S::TaskHandle active{};
        assert(!scheduler.current(id, active) && scheduler.queued(id) == 0);
    }
    assert(scheduler.retire(handle));
    std::puts("[PASS] 80000 persistent task context migrations across 8 host scheduler threads");
    std::puts("[PASS] Single entry, nested frames, local state and deterministic checksum preserved");
    std::puts("[PASS] Running/stopping migration rejected; source stack left before ownership release");
    std::puts("[PASS] Exclusive dispatch, fresh return context, terminal handoff and retirement");
}
