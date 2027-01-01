#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>
#include "../../kernel/arch/x86/scheduler_context64.h"

namespace C = YuanxiangOS::X86::SchedulerContext64;
namespace {
constexpr uint32_t WorkerCount = 8;
constexpr uint32_t TaskCount = 2;
constexpr uint32_t Iterations = 10000;
constexpr uint32_t StackBytes = 16384;
constexpr uint64_t Canary = 0x4752415048435458ULL;

struct Task {
    alignas(16) uint64_t stack[StackBytes / sizeof(uint64_t)]{};
    uintptr_t saved_rsp = 0;
    uintptr_t* scheduler_rsp = nullptr;
    uint64_t seed = 0;
    uint64_t result = 0;
    uint32_t progress = 0;
    uint32_t entries = 0;
    bool finished = false;
};

struct Worker {
    uintptr_t scheduler_rsp = 0;
    Task tasks[TaskCount];
};
Worker workers[WorkerCount];

uintptr_t read_rsp() {
    uintptr_t value;
    asm volatile("mov %%rsp, %0" : "=r"(value) :: "memory");
    return value;
}

C::StackRange range(Task& task) {
    const auto bottom = reinterpret_cast<uintptr_t>(task.stack);
    return {bottom, bottom + StackBytes};
}

void suspend(Task& task) {
    assert(task.scheduler_rsp && *task.scheduler_rsp);
    scheduler_context_switch64(&task.saved_rsp, *task.scheduler_rsp);
}

__attribute__((noinline)) void nested(Task& task, uint32_t depth) {
    volatile uint64_t local[16];
    for (uint32_t i = 0; i < 16; ++i) local[i] = task.seed ^ (uint64_t(depth) << 32) ^ i;
    const auto original_rsp = read_rsp();
    if (depth) {
        nested(task, depth - 1);
    } else {
        uint64_t accumulator = task.seed;
        for (uint32_t i = 0; i < Iterations; ++i) {
            accumulator = accumulator * 6364136223846793005ULL + 1442695040888963407ULL;
            task.result = accumulator;
            ++task.progress;
            suspend(task);
            assert(read_rsp() == original_rsp);
            assert(task.result == accumulator);
            for (uint32_t n = 0; n < 16; ++n) assert(local[n] == (task.seed ^ n));
        }
    }
    assert(read_rsp() == original_rsp);
    for (uint32_t i = 0; i < 16; ++i)
        assert(local[i] == (task.seed ^ (uint64_t(depth) << 32) ^ i));
}

void entry(void* argument) {
    auto& task = *static_cast<Task*>(argument);
    ++task.entries;
    assert(task.entries == 1);
    assert(read_rsp() >= range(task).bottom + 64 && read_rsp() < range(task).top);
    nested(task, 5);
    task.finished = true;
    suspend(task);
    __builtin_trap();
}

void run_worker(uint32_t id) {
    auto& worker = workers[id];
    for (uint32_t n = 0; n < TaskCount; ++n) {
        auto& task = worker.tasks[n];
        task.seed = (uint64_t(id + 1) << 32) | (n + 1);
        task.scheduler_rsp = &worker.scheduler_rsp;
        for (uint32_t i = 0; i < 8; ++i) task.stack[i] = Canary;
        assert(C::initialize(range(task), entry, &task, task.saved_rsp));
        assert(!C::initialize(range(task), entry, &task, task.saved_rsp));
    }
    for (uint32_t step = 0; step <= Iterations; ++step) {
        for (auto& task : worker.tasks) {
            assert(!task.finished);
            assert(C::valid_frame(range(task), task.saved_rsp));
            const auto original_rsp = read_rsp();
            scheduler_context_switch64(&worker.scheduler_rsp, task.saved_rsp);
            assert(read_rsp() == original_rsp);
            assert(C::valid_frame(range(task), task.saved_rsp));
            assert(task.entries == 1);
            assert(task.progress == (step < Iterations ? step + 1 : Iterations));
            assert(task.finished == (step == Iterations));
            for (uint32_t i = 0; i < 8; ++i) assert(task.stack[i] == Canary);
        }
    }
    for (auto& task : worker.tasks) {
        uint64_t expected = task.seed;
        for (uint32_t i = 0; i < Iterations; ++i)
            expected = expected * 6364136223846793005ULL + 1442695040888963407ULL;
        assert(task.result == expected);
        assert(task.finished && task.entries == 1 && task.progress == Iterations);
    }
}
}

int main() {
    uintptr_t invalid = 0;
    assert(!C::initialize({0, 0}, entry, nullptr, invalid));
    assert(!C::initialize(range(workers[0].tasks[0]), nullptr, nullptr, invalid));
    assert(!C::valid_frame(range(workers[0].tasks[0]), range(workers[0].tasks[0]).top));
    assert(invalid == 0);
    std::thread threads[WorkerCount];
    for (uint32_t id = 0; id < WorkerCount; ++id) threads[id] = std::thread(run_worker, id);
    for (auto& thread : threads) thread.join();
    std::puts("[PASS] 8 scheduler threads, 16 independent persistent task stacks");
    std::puts("[PASS] 160000 cooperative yields and resumptions; all tasks entered exactly once");
    std::puts("[PASS] Nested call frames, local variables, original RSP, checksums and canaries preserved");
    std::puts("[PASS] 16 terminal handoffs; invalid and repeated initialization rejected");
}
