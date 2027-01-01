#include "../../kernel/sync/atomic.h"
#include "../../kernel/sync/spinlock.h"
#include "../../kernel/sync/lock_order.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include <type_traits>

using namespace YuanxiangOS::Sync;

static_assert(!std::is_copy_constructible_v<AtomicU32>);
static_assert(!std::is_copy_constructible_v<SpinLock>);
static_assert(!std::is_copy_constructible_v<SpinGuard>);
static_assert(!std::is_move_constructible_v<SpinGuard>);

template<typename T, typename A>
static void check_atomic() {
    A value{5};
    assert(value.load_relaxed() == 5);
    value.store_release(7);
    assert(value.load_acquire() == 7);
    assert(value.exchange_acq_rel(9) == 7);
    assert(value.fetch_add_relaxed(3) == 9);
    assert(value.fetch_or_acq_rel(1) == 12);
    assert(value.fetch_and_acq_rel(12) == 13);
    T expected = 0;
    assert(!value.compare_exchange_acq_rel(expected, 20));
    assert(expected == 12);
    assert(value.compare_exchange_acq_rel(expected, 20));
    expected = 20;
    assert(value.compare_exchange_acquire(expected, 21));
    value.store_relaxed(0);
    assert(value.load_acquire() == 0);
}

static void check_publication() {
    AtomicU32 sequence;
    AtomicU32 acknowledged;
    uint64_t payload = 0;
    constexpr uint32_t iterations = 100000;
    std::thread writer([&] {
        for (uint32_t i = 1; i <= iterations; ++i) {
            while (acknowledged.load_acquire() != i - 1) cpu_relax();
            payload = uint64_t(i) * 7919u;
            sequence.store_release(i);
        }
    });
    std::thread reader([&] {
        for (uint32_t i = 1; i <= iterations; ++i) {
            while (sequence.load_acquire() != i) cpu_relax();
            assert(payload == uint64_t(i) * 7919u);
            acknowledged.store_release(i);
        }
    });
    writer.join();
    reader.join();
    assert(acknowledged.load_acquire() == iterations);
}

static void check_contention(uint32_t workers) {
    SpinLock lock;
    AtomicU32 ready;
    AtomicU32 start;
    AtomicU32 occupants;
    AtomicU64 atomic_count;
    uint64_t protected_count = 0;
    constexpr uint32_t iterations = 50000;
    std::vector<std::thread> threads;
    for (uint32_t i = 0; i < workers; ++i) {
        threads.emplace_back([&] {
            ready.fetch_add_relaxed(1);
            while (!start.load_acquire()) cpu_relax();
            for (uint32_t n = 0; n < iterations; ++n) {
                atomic_count.fetch_add_relaxed(1);
                SpinGuard guard(lock);
                assert(occupants.exchange_acq_rel(1) == 0);
                ++protected_count;
                assert(occupants.exchange_acq_rel(0) == 1);
            }
        });
    }
    while (ready.load_acquire() != workers) cpu_relax();
    start.store_release(1);
    for (auto& thread : threads) thread.join();
    const uint64_t expected = uint64_t(workers) * iterations;
    assert(protected_count == expected);
    assert(atomic_count.load_acquire() == expected);
    assert(occupants.load_acquire() == 0);
    assert(lock.try_lock());
    assert(!lock.try_lock());
    lock.unlock();
    { SpinGuard guard(lock); assert(!lock.try_lock()); }
    assert(lock.try_lock());
    lock.unlock();
    std::printf("[PASS] %u host threads; %llu atomic increments and protected updates\n",
                workers, static_cast<unsigned long long>(expected));
}

static void check_order() {
    LockOrderTracker tracker;
    int a = 0, b = 0, c = 0;
    assert(tracker.empty() && tracker.may_block());
    assert(!tracker.record_release(&a));
    assert(!tracker.record_acquire(LockRank::CpuRegistry, nullptr));
    assert(!tracker.record_acquire(static_cast<LockRank>(0), &a));
    assert(tracker.record_acquire(LockRank::Scheduler, &a));
    assert(!tracker.may_block());
    assert(!tracker.record_acquire(LockRank::Scheduler, &a));
    assert(!tracker.record_acquire(LockRank::Scheduler, &b));
    assert(!tracker.record_acquire(LockRank::CpuRegistry, &b));
    assert(!tracker.record_acquire(LockRank::PhysicalMemory, &a));
    assert(tracker.record_acquire(LockRank::AddressSpace, &b));
    assert(tracker.record_acquire(LockRank::PhysicalMemory, &c));
    assert(!tracker.record_release(&a));
    assert(!tracker.record_release(&b));
    assert(tracker.depth() == 3);
    assert(tracker.record_release(&c));
    assert(tracker.record_release(&b));
    assert(tracker.record_release(&a));
    assert(tracker.empty() && tracker.may_block());
    std::puts("[PASS] Lock hierarchy, recursion, invalid rank and LIFO validation");
}

int main() {
    check_atomic<uint32_t, AtomicU32>();
    check_atomic<uint64_t, AtomicU64>();
    std::puts("[PASS] Lock-free 32-bit and 64-bit atomic operations");
    check_publication();
    std::puts("[PASS] Acquire/release publication: 100000 round trips");
    for (uint32_t workers : {1u, 2u, 4u, 8u}) check_contention(workers);
    check_order();
    std::puts("[PASS] SMP synchronization host acceptance 7/7");
    return 0;
}
