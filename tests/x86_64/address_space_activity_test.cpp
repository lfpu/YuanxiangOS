#include "../../kernel/memory/address_space_activity.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>

using namespace YuanxiangOS::Memory::Smp;
using YuanxiangOS::Sync::AtomicU32;
using YuanxiangOS::Sync::cpu_relax;

static void check_membership() {
    AddressSpaceActivity state;
    AddressSpaceActivity::Snapshot snapshot{};
    assert(!state.snapshot(snapshot));
    assert(!state.reserve_cpu(0));
    assert(!state.retire());
    assert(!state.initialize(0));
    assert(!state.initialize(0x1001));
    assert(state.initialize(0x1000));
    assert(!state.initialize(0x2000));
    assert(!state.reserve_cpu(MaxCpus));
    assert(!state.release_cpu(MaxCpus));
    assert(state.reserve_cpu(0));
    assert(!state.reserve_cpu(0));
    assert(state.reserve_cpu(7));
    assert(!state.release_cpu(3));
    assert(!state.retire());
    assert(state.snapshot(snapshot) && snapshot.active == 0x81);
    assert(state.release_cpu(0));
    assert(state.release_cpu(7));
    assert(state.retire());
    assert(!state.retire());
    assert(!state.reserve_cpu(0));
    assert(!state.initialize(0x1000));
    std::puts("[PASS] Bounded membership, active-space retirement rejection and irreversible retirement");
}

static void check_switch() {
    AddressSpaceActivity source, destination;
    AddressSpaceActivity::Snapshot a{}, b{};
    assert(source.initialize(0x1000));
    assert(destination.initialize(0x2000));
    assert(source.reserve_cpu(2));
    assert(destination.reserve_cpu(2));
    assert(source.snapshot(a) && destination.snapshot(b));
    assert(a.active == 4 && b.active == 4);
    assert(!source.retire() && !destination.retire());
    // Model a completed hardware switch. Hardware execution is not tested.
    assert(source.release_cpu(2));
    assert(source.retire());
    assert(destination.snapshot(b) && b.active == 4);
    assert(!destination.retire());
    assert(destination.release_cpu(2));
    assert(destination.retire());
    std::puts("[PASS] Conservative overlapping membership during directory switch");
}

static void check_invalidation() {
    AddressSpaceActivity state;
    AddressSpaceActivity::Invalidation request{}, other{};
    AddressSpaceActivity::Snapshot snapshot{};
    assert(!state.begin_invalidation(request));
    assert(state.initialize(0x3000));
    assert(state.reserve_cpu(0));
    assert(state.reserve_cpu(2));
    assert(state.reserve_cpu(7));
    assert(state.begin_invalidation(request));
    assert(request.directory == 0x3000 && request.generation == 1 && request.targets == 0x85);
    assert(!state.begin_invalidation(other));
    assert(!state.reserve_cpu(1));
    assert(!state.release_cpu(2));
    assert(!state.finish_invalidation(1));
    assert(!state.acknowledge(0, 0x4000, 1));
    assert(!state.acknowledge(0, 0x3000, 0));
    assert(!state.acknowledge(1, 0x3000, 1));
    assert(!state.acknowledge(MaxCpus, 0x3000, 1));
    assert(state.acknowledge(0, 0x3000, 1));
    assert(!state.acknowledge(0, 0x3000, 1));
    assert(state.acknowledge(2, 0x3000, 1));
    assert(state.snapshot(snapshot) && snapshot.pending == 0x80);
    assert(!state.finish_invalidation(1));
    assert(!state.retire());
    assert(state.acknowledge(7, 0x3000, 1));
    assert(!state.finish_invalidation(2));
    assert(state.finish_invalidation(1));
    assert(!state.finish_invalidation(1));
    assert(state.begin_invalidation(other) && other.generation == 2);
    assert(!state.acknowledge(0, 0x3000, 1));
    assert(state.acknowledge(0, 0x3000, 2));
    assert(state.acknowledge(2, 0x3000, 2));
    assert(state.acknowledge(7, 0x3000, 2));
    assert(state.finish_invalidation(2));
    for (uint32_t id : {0u, 2u, 7u}) assert(state.release_cpu(id));
    assert(state.begin_invalidation(other) && other.targets == 0 && other.generation == 3);
    assert(!state.retire());
    assert(state.finish_invalidation(3));
    assert(state.retire());
    std::puts("[PASS] Frozen target set, stale/duplicate acknowledgment rejection and incomplete invalidation retention");
}

static void check_concurrent_acknowledgments() {
    AddressSpaceActivity state;
    assert(state.initialize(0x5000));
    AtomicU32 ready, command, completed;
    constexpr uint32_t rounds = 10000;
    std::vector<std::thread> threads;
    for (uint32_t id = 0; id < MaxCpus; ++id) {
        threads.emplace_back([&, id] {
            assert(state.reserve_cpu(id));
            ready.fetch_add_relaxed(1);
            for (uint32_t generation = 1; generation <= rounds; ++generation) {
                while (command.load_acquire() != generation) cpu_relax();
                assert(state.acknowledge(id, 0x5000, generation));
                completed.fetch_add_relaxed(1);
            }
        });
    }
    while (ready.load_acquire() != MaxCpus) cpu_relax();
    for (uint32_t generation = 1; generation <= rounds; ++generation) {
        AddressSpaceActivity::Invalidation request{};
        assert(state.begin_invalidation(request));
        assert(request.targets == ValidCpuMask && request.generation == generation);
        assert(!state.finish_invalidation(generation));
        command.store_release(generation);
        while (completed.load_acquire() != generation * MaxCpus) cpu_relax();
        assert(state.finish_invalidation(generation));
    }
    for (auto& thread : threads) thread.join();
    AddressSpaceActivity::Snapshot snapshot{};
    assert(state.snapshot(snapshot));
    assert(snapshot.active == ValidCpuMask && !snapshot.pending && !snapshot.invalidating);
    // Host threads have stopped. Model confirmed departure of all CPUs.
    for (uint32_t id = 0; id < MaxCpus; ++id) assert(state.release_cpu(id));
    assert(state.retire());
    std::puts("[PASS] Eight concurrent participants; 10000 generations and 80000 acknowledgments");
}

int main() {
    check_membership();
    check_switch();
    check_invalidation();
    check_concurrent_acknowledgments();
    std::puts("[PASS] Address-space activity host acceptance 4/4");
}
