#include "../../kernel/platform/cpu_local_context.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <type_traits>
#include <vector>

using namespace YuanxiangOS::Platform;
using namespace YuanxiangOS::Platform::CpuLocal;
using YuanxiangOS::Sync::LockRank;

static_assert(!std::is_copy_constructible_v<Context>);
static_assert(!std::is_move_constructible_v<Context>);
static_assert(!std::is_copy_constructible_v<Storage>);
static_assert(!std::is_move_constructible_v<Storage>);

static void check_lifecycle() {
    Context context;
    ContextSnapshot snapshot{};
    assert(!context.published());
    assert(!context.publish());
    assert(!context.snapshot(snapshot));
    assert(!context.matches(0, 0));
    assert(!context.set_current(0x1000, 0));
    assert(!context.prepare(8, 0, 0x1000));
    assert(!context.prepare(0, UINT32_MAX, 0x1000));
    assert(!context.prepare(0, 0, 0));
    assert(!context.prepare(0, 0, 0x1001));
    assert(!context.prepare(0, 0, 1ULL << 52));
    assert(context.prepare(0, 17, 0x1000));
    assert(!context.prepare(1, 18, 0x2000));
    assert(!context.snapshot(snapshot));
    assert(context.publish());
    assert(!context.publish());
    assert(!context.prepare(0, 17, 0x1000));
    assert(context.matches(0, 17));
    assert(!context.matches(1, 17));
    assert(!context.matches(0, 18));
    assert(context.snapshot(snapshot));
    assert(snapshot.logical_id == 0 && snapshot.apic_id == 17);
    assert(snapshot.directory == 0x1000 && snapshot.current_context == 0);
    std::puts("[PASS] CPU-local preparation, publication, identity and immutable lifecycle");
}

static void check_current() {
    Context context;
    ContextSnapshot snapshot{};
    assert(context.prepare(1, 31, 0x2000));
    assert(context.publish());
    assert(context.set_current(0x3000, 0x12345678));
    assert(context.snapshot(snapshot));
    assert(snapshot.directory == 0x3000 && snapshot.current_context == 0x12345678);
    assert(!context.set_current(0x3001, 0));
    int lock_identity = 0;
    assert(context.locks().record_acquire(LockRank::Scheduler, &lock_identity));
    assert(!context.set_current(0x4000, 0));
    assert(context.snapshot(snapshot));
    assert(snapshot.directory == 0x3000 && snapshot.current_context == 0x12345678);
    assert(context.locks().record_release(&lock_identity));
    assert(context.set_current(0x4000, 0));
    assert(context.snapshot(snapshot));
    assert(snapshot.directory == 0x4000 && snapshot.current_context == 0);
    std::puts("[PASS] Owner-local context updates; held-lock context switch rejected");
}

static void check_independent_storage() {
    Storage storage;
    assert(!storage.slot(CpuRuntime::MaxRuntimeCpus));
    for (uint32_t id = 0; id < CpuRuntime::MaxRuntimeCpus; ++id) {
        auto* context = storage.slot(id);
        assert(context && reinterpret_cast<uintptr_t>(context) % 64 == 0);
        assert(context->prepare(id, id * 17 + 3, 0x1000));
        for (uint32_t other = 0; other < id; ++other)
            assert(storage.slot(other) != context);
    }
    std::vector<std::thread> threads;
    for (uint32_t id = 0; id < CpuRuntime::MaxRuntimeCpus; ++id) {
        threads.emplace_back([&, id] {
            auto* context = storage.slot(id);
            while (!context->published()) YuanxiangOS::Sync::cpu_relax();
            assert(context->matches(id, id * 17 + 3));
            for (uint32_t n = 0; n < 100000; ++n) {
                const uintptr_t value = uintptr_t(id + 1) * 1000000 + n;
                const uintptr_t directory = uintptr_t(id + 1) << 12;
                assert(context->set_current(directory, value));
                ContextSnapshot snapshot{};
                assert(context->snapshot(snapshot));
                assert(snapshot.logical_id == id && snapshot.apic_id == id * 17 + 3);
                assert(snapshot.directory == directory && snapshot.current_context == value);
                assert(context->locks().record_acquire(LockRank::AddressSpace, context));
                assert(context->locks().record_release(context));
            }
        });
    }
    for (uint32_t id = 0; id < CpuRuntime::MaxRuntimeCpus; ++id)
        assert(storage.slot(id)->publish());
    for (auto& thread : threads) thread.join();
    std::puts("[PASS] Eight independently owned contexts; 800000 context updates and lock tracking cycles");
}

int main() {
    check_lifecycle();
    check_current();
    check_independent_storage();
    std::puts("[PASS] CPU-local context host acceptance 3/3");
}
