#ifndef YUANXIANGOS_SYNC_ATOMIC_H
#define YUANXIANGOS_SYNC_ATOMIC_H

#include <stdint.h>

namespace YuanxiangOS::Sync {

// Native x86 synchronization primitives use naturally aligned,
// always-lock-free unsigned integer types. AMD64 supports 32-bit and
// 64-bit atomics; legacy i386 exposes only the 32-bit alias.
// No libatomic fallback, dynamic initialization, allocation, exceptions
// or hidden runtime locks.
template<typename T>
class alignas(sizeof(T)) AtomicUnsigned {
    static_assert(__is_same(T, uint32_t) || __is_same(T, uint64_t),
                  "Unsupported atomic type");
    static_assert(__atomic_always_lock_free(sizeof(T), nullptr),
                  "Atomic operation must be lock-free");
public:
    constexpr explicit AtomicUnsigned(T initial = 0) noexcept : value_(initial) {}
    AtomicUnsigned(const AtomicUnsigned&) = delete;
    AtomicUnsigned& operator=(const AtomicUnsigned&) = delete;
    AtomicUnsigned(AtomicUnsigned&&) = delete;
    AtomicUnsigned& operator=(AtomicUnsigned&&) = delete;

    T load_relaxed() const noexcept {
        return __atomic_load_n(&value_, __ATOMIC_RELAXED);
    }
    T load_acquire() const noexcept {
        return __atomic_load_n(&value_, __ATOMIC_ACQUIRE);
    }
    void store_relaxed(T value) noexcept {
        __atomic_store_n(&value_, value, __ATOMIC_RELAXED);
    }
    void store_release(T value) noexcept {
        __atomic_store_n(&value_, value, __ATOMIC_RELEASE);
    }
    T exchange_acq_rel(T value) noexcept {
        return __atomic_exchange_n(&value_, value, __ATOMIC_ACQ_REL);
    }
    T fetch_add_relaxed(T value) noexcept {
        return __atomic_fetch_add(&value_, value, __ATOMIC_RELAXED);
    }
    T fetch_or_acq_rel(T value) noexcept {
        return __atomic_fetch_or(&value_, value, __ATOMIC_ACQ_REL);
    }
    T fetch_and_acq_rel(T value) noexcept {
        return __atomic_fetch_and(&value_, value, __ATOMIC_ACQ_REL);
    }
    bool compare_exchange_acq_rel(T& expected, T desired) noexcept {
        return __atomic_compare_exchange_n(&value_, &expected, desired, false,
                                           __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    bool compare_exchange_acquire(T& expected, T desired) noexcept {
        return __atomic_compare_exchange_n(&value_, &expected, desired, false,
                                           __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }
private:
    T value_;
};

using AtomicU32 = AtomicUnsigned<uint32_t>;

static_assert(sizeof(AtomicU32) == sizeof(uint32_t));
static_assert(alignof(AtomicU32) >= sizeof(uint32_t));

// The legacy i386 target uses only native 32-bit atomic locks.
// Do not instantiate unsupported 64-bit atomics or introduce libatomic
// dependencies merely by including the shared synchronization header.
// The AMD64 ABI retains its unconditional lock-free guarantee.
#if defined(__x86_64__)
using AtomicU64 = AtomicUnsigned<uint64_t>;
static_assert(sizeof(AtomicU64) == sizeof(uint64_t));
static_assert(alignof(AtomicU64) >= sizeof(uint64_t));
#endif

inline void cpu_relax() noexcept {
    asm volatile("pause" ::: "memory");
}

}
#endif
