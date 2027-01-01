#include <cassert>
#include <cstdio>
#include <cstdint>
#include <thread>
#include "../../kernel/arch/x86/scheduler_fpu_switch64.h"

namespace F = YuanxiangOS::X86::FpuContext64;
namespace S = YuanxiangOS::X86::SchedulerFpu64;
namespace C = YuanxiangOS::X86::SchedulerContext64;

namespace {
constexpr uint32_t CpuCount = 8;
constexpr uint32_t Rounds = 10000;
constexpr uint32_t StackBytes = 16384;
struct alignas(64) Worker {
    S::Context scheduler;
    S::Context task;
    F::Image original;
    F::Image expected;
    F::Image observed;
    alignas(16) uint64_t stack[StackBytes / 8]{};
    uint32_t mask = 0;
    uint32_t id = 0;
    uint32_t entries = 0;
    uint32_t progress = 0;
    bool finished = false;
    bool valid = true;
};
Worker workers[CpuCount];

C::StackRange range(Worker& worker) {
    const auto bottom = reinterpret_cast<uintptr_t>(worker.stack);
    return {bottom, bottom + StackBytes};
}

bool equal(const F::Image& a, const F::Image& b) {
    for (uint32_t i = 0; i < 5; ++i)
        if (a.bytes[i] != b.bytes[i]) return false;
    if (F::read32(a, 24) != F::read32(b, 24)) return false;
    for (uint32_t slot = 0; slot < 8; ++slot)
        for (uint32_t n = 0; n < 10; ++n)
            if (a.bytes[32 + slot * 16 + n] != b.bytes[32 + slot * 16 + n]) return false;
    for (uint32_t i = 160; i < 416; ++i)
        if (a.bytes[i] != b.bytes[i]) return false;
    return true;
}

void entry(void* argument) {
    auto& w = *static_cast<Worker*>(argument);
    ++w.entries;
    F::save(w.observed);
    w.valid = equal(w.observed, w.task.floating_point);
    for (uint32_t step = 0; step < Rounds; ++step) {
        F::initialize(w.expected, w.mask);
        w.expected.bytes[4] = 0xff;
        w.expected.bytes[1] = 0x07;
        F::write32(w.expected, 24, F::DefaultMxcsr | 0x2000);
        for (uint32_t slot = 0; slot < 8; ++slot) {
            const uint32_t offset = 32 + slot * 16;
            for (uint32_t n = 0; n < 8; ++n)
                w.expected.bytes[offset + n] = static_cast<uint8_t>(step + slot * 23 + n * 19 + w.id);
            w.expected.bytes[offset + 7] |= 0x80;
            w.expected.bytes[offset + 8] = static_cast<uint8_t>(slot + 1);
            w.expected.bytes[offset + 9] = 0x40;
        }
        for (uint32_t i = 160; i < 416; ++i)
            w.expected.bytes[i] = static_cast<uint8_t>(step * 11 + i * 37 + w.id * 19);
        w.valid = F::restore(w.expected, w.mask) && w.valid;
        ++w.progress;
        scheduler_fpu_switch64(&w.task.saved_rsp, w.scheduler.saved_rsp,
                              &w.task.floating_point, &w.scheduler.floating_point);
        F::save(w.observed);
        w.valid = equal(w.expected, w.observed) && w.valid;
    }
    w.finished = true;
    scheduler_fpu_switch64(&w.task.saved_rsp, w.scheduler.saved_rsp,
                          &w.task.floating_point, &w.scheduler.floating_point);
    __builtin_trap();
}

void run(uint32_t id) {
    auto& w = workers[id];
    w.id = id;
    F::save(w.original);
    w.mask = F::effective_mask(F::read32(w.original, 28));
    assert(S::initialize(w.task, range(w), entry, &w, w.mask));
    F::Image scheduler_pattern;
    assert(F::initialize(scheduler_pattern, w.mask));
    F::write32(scheduler_pattern, 24, F::DefaultMxcsr | 0x4000);
    for (uint32_t i = 160; i < 416; ++i)
        scheduler_pattern.bytes[i] = static_cast<uint8_t>(i * 17 + id * 13 + 91);
    assert(F::restore(scheduler_pattern, w.mask));
    for (uint32_t step = 0; step <= Rounds; ++step) {
        if (!S::transfer(w.scheduler, w.task, range(w), w.mask)) __builtin_trap();
        F::save(w.observed);
        w.valid = equal(scheduler_pattern, w.observed) && w.valid;
        if (!w.finished) w.valid = equal(w.expected, w.task.floating_point) && w.valid;
    }
    assert(F::restore(w.original, w.mask));
    assert(w.valid && w.finished && w.entries == 1 && w.progress == Rounds);
}
}

int main() {
    std::thread threads[CpuCount];
    for (uint32_t id = 0; id < CpuCount; ++id) threads[id] = std::thread(run, id);
    for (auto& thread : threads) thread.join();
    std::puts("[PASS] 80000 cooperative integer/x87/SSE context resumptions across 8 host threads");
    std::puts("[PASS] All task and scheduler floating-point states preserved independently");
    std::puts("[PASS] Fresh context isolation, single entry and terminal handoff");
}
