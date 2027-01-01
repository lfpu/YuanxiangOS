#ifndef YUANXIANGOS_SYNC_SPINLOCK_H
#define YUANXIANGOS_SYNC_SPINLOCK_H

#include "atomic.h"

namespace YuanxiangOS::Sync {

// Non-recursive test-and-test-and-set lock. Acquire/release protects ordinary
// shared memory. Interrupt exclusion and lock ordering are caller obligations.
// Never wait for an IPI acknowledgment, sleep, or call a scheduler while held.
// This primitive is not NMI-safe and does not guarantee FIFO fairness.
class SpinLock {
public:
    constexpr SpinLock() noexcept = default;
    SpinLock(const SpinLock&) = delete;
    SpinLock& operator=(const SpinLock&) = delete;
    SpinLock(SpinLock&&) = delete;
    SpinLock& operator=(SpinLock&&) = delete;

    bool try_lock() noexcept {
        uint32_t expected = 0;
        return state_.compare_exchange_acquire(expected, 1);
    }
    void lock() noexcept {
        for (;;) {
            while (state_.load_relaxed() != 0) cpu_relax();
            if (try_lock()) return;
        }
    }
    // Only the acquiring execution context may unlock.
    void unlock() noexcept {
        state_.store_release(0);
    }
private:
    AtomicU32 state_{0};
};

class SpinGuard {
public:
    explicit SpinGuard(SpinLock& lock) noexcept : lock_(lock) { lock_.lock(); }
    ~SpinGuard() noexcept { lock_.unlock(); }
    SpinGuard(const SpinGuard&) = delete;
    SpinGuard& operator=(const SpinGuard&) = delete;
    SpinGuard(SpinGuard&&) = delete;
    SpinGuard& operator=(SpinGuard&&) = delete;
private:
    SpinLock& lock_;
};

}
#endif
