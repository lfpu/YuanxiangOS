#include <stdint.h>
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

extern "C" uint64_t scheduler_stack_call64(uintptr_t stack_top,
    uint64_t (*entry)(void*, uintptr_t), void* argument);

extern "C" uint64_t scheduler_stack_register_probe(uintptr_t stack_top,
    uint64_t (*entry)(void*, uintptr_t), void* argument);

namespace {
constexpr uint32_t CpuCount = 8;
constexpr uint32_t StackBytes = 16384;
constexpr uint32_t Iterations = 10000;
constexpr uint64_t Canary = 0x475241504853544BULL;

struct alignas(64) Worker {
    alignas(16) uint64_t stack[StackBytes / sizeof(uint64_t)];
    uintptr_t caller_rsp;
    uint64_t seed;
    uint32_t calls;
};

Worker workers[CpuCount]{};

uintptr_t read_rsp() {
    uintptr_t value;
    asm volatile("mov %%rsp, %0" : "=r"(value));
    return value;
}

uint64_t callback(void* argument, uintptr_t suspended_rsp) {
    auto& worker = *static_cast<Worker*>(argument);
    const uintptr_t bottom = reinterpret_cast<uintptr_t>(worker.stack);
    const uintptr_t top = bottom + StackBytes;
    const uintptr_t rsp = read_rsp();
    assert(rsp >= bottom + 64 && rsp < top);
    assert((suspended_rsp & 15u) == 8u);
    assert(suspended_rsp < bottom || suspended_rsp >= top);
    assert(suspended_rsp <= worker.caller_rsp);
    assert(worker.caller_rsp - suspended_rsp < 4096);
    volatile uint64_t scratch[32];
    for (uint32_t i = 0; i < 32; ++i) scratch[i] = worker.seed + i;
    for (uint32_t i = 0; i < 32; ++i) assert(scratch[i] == worker.seed + i);
    ++worker.calls;
    return worker.seed ^ Canary;
}

void run_worker(uint32_t id) {
    auto& worker = workers[id];
    const uintptr_t top = reinterpret_cast<uintptr_t>(worker.stack) + StackBytes;
    assert(!(top & 15u));
    for (uint32_t i = 0; i < 8; ++i) worker.stack[i] = Canary;
    for (uint32_t round = 0; round < Iterations; ++round) {
        worker.seed = (uint64_t(id) << 32) | round;
        worker.caller_rsp = read_rsp();
        const uint64_t result = scheduler_stack_call64(top, callback, &worker);
        assert(result == (worker.seed ^ Canary));
        assert(read_rsp() == worker.caller_rsp);
        for (uint32_t i = 0; i < 8; ++i) assert(worker.stack[i] == Canary);
    }
    assert(worker.calls == Iterations);
    for (uint32_t round = 0; round < Iterations; ++round) {
        worker.seed = (uint64_t(id) << 32) | round;
        worker.caller_rsp = read_rsp();
        assert(scheduler_stack_register_probe(top, callback, &worker) == 1);
        assert(read_rsp() == worker.caller_rsp);
        for (uint32_t i = 0; i < 8; ++i) assert(worker.stack[i] == Canary);
    }
    assert(worker.calls == Iterations * 2);
}
}

int main() {
    std::thread threads[CpuCount];
    for (uint32_t id = 0; id < CpuCount; ++id)
        threads[id] = std::thread(run_worker, id);
    for (auto& thread : threads) thread.join();
    std::puts("[PASS] Eight independent alternate stacks; 80000 actual stack calls");
    std::puts("[PASS] Suspended frame alignment, callback result, original RSP and stack canaries");
    std::puts("[PASS] Additional 80000 stack calls preserved RBP, RBX and R12-R15 sentinels");
}
