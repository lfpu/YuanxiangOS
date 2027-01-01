#include "../../kernel/platform/smp_work_gate.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>

using namespace YuanxiangOS::Platform::SmpFixture;
using YuanxiangOS::Sync::cpu_relax;

static void lifecycle() {
    WorkGate gate;
    assert(gate.state() == WorkState::Uninitialized);
    assert(!gate.start());
    assert(!gate.arrive(0));
    assert(!gate.abort());
    assert(!gate.initialize(0));
    assert(!gate.initialize(2));
    assert(!gate.initialize(0x101));
    assert(gate.initialize(0x83));
    assert(!gate.initialize(1));
    assert(!gate.arrive(8));
    assert(!gate.arrive(2));
    assert(gate.arrive(0));
    assert(!gate.arrive(0));
    assert(gate.arrive(1));
    assert(!gate.start());
    assert(!gate.permitted(0));
    assert(!gate.complete(0));
    assert(gate.arrive(7));
    assert(gate.arrived() == 0x83);
    assert(gate.start());
    assert(!gate.start());
    assert(!gate.arrive(7));
    assert(gate.permitted(0));
    assert(!gate.permitted(2));
    assert(gate.complete(0));
    assert(!gate.complete(0));
    assert(!gate.permitted(0));
    assert(!gate.finish());
    assert(gate.complete(1));
    assert(gate.complete(7));
    assert(gate.finish());
    assert(gate.state() == WorkState::Completed);
    assert(!gate.abort());
    assert(!gate.start());
    assert(!gate.initialize(1));
    std::puts("[PASS] One-shot work gate; all arrivals and completions required");
}

static void abort_waiting() {
    WorkGate gate;
    assert(gate.initialize(7));
    assert(gate.arrive(0));
    assert(gate.arrive(1));
    assert(gate.abort());
    assert(gate.state() == WorkState::Aborted);
    assert(!gate.arrive(2));
    assert(!gate.start());
    assert(!gate.permitted(0));
    assert(!gate.finish());
    assert(!gate.initialize(1));
    std::puts("[PASS] Partial startup abort; no late participant or restart authorized");
}

static void abort_running() {
    WorkGate gate;
    assert(gate.initialize(3));
    assert(gate.arrive(0));
    assert(gate.arrive(1));
    assert(gate.start());
    assert(gate.complete(0));
    assert(gate.fail(1));
    assert(gate.state() == WorkState::Aborted);
    assert(gate.failed() == 2);
    assert(gate.completed() == 1);
    assert(!gate.permitted(1));
    assert(!gate.complete(1));
    assert(!gate.finish());
    assert(!gate.start());
    std::puts("[PASS] Worker failure; partial results cannot authorize success or reuse");
}

static void concurrent(uint32_t cpus) {
    WorkGate gate;
    const uint32_t mask = (1u << cpus) - 1u;
    uint64_t results[8]{};
    assert(gate.initialize(mask));
    std::vector<std::thread> threads;
    for (uint32_t id = 0; id < cpus; ++id) {
        threads.emplace_back([&, id] {
            assert(gate.arrive(id));
            while (gate.state() == WorkState::Waiting) cpu_relax();
            assert(gate.permitted(id));
            results[id] = uint64_t(id + 1) * 7919u;
            assert(gate.complete(id));
        });
    }
    while (gate.arrived() != mask) cpu_relax();
    assert(!gate.finish());
    assert(gate.start());
    while (gate.completed() != mask) cpu_relax();
    assert(gate.finish());
    // Check published ordinary memory before joining the worker threads.
    for (uint32_t id = 0; id < cpus; ++id)
        assert(results[id] == uint64_t(id + 1) * 7919u);
    for (auto& thread : threads) thread.join();
    std::printf("[PASS] %u concurrent workers; result publication verified\n", cpus);
}

int main() {
    lifecycle();
    abort_waiting();
    abort_running();
    for (uint32_t cpus : {1u, 2u, 4u, 8u}) concurrent(cpus);
    std::puts("[PASS] SMP one-shot work gate host acceptance 7/7");
}
