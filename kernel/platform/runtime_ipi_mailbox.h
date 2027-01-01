#ifndef YUANXIANGOS_PLATFORM_RUNTIME_IPI_MAILBOX_H
#define YUANXIANGOS_PLATFORM_RUNTIME_IPI_MAILBOX_H

#include "runtime_ipi.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Platform::RuntimeIpi {

struct Request {
    uint64_t generation;
    uint32_t vector;
    uintptr_t directory;
    uintptr_t address;
};

// Permanently allocated single-producer, single-receiver mailbox.
// A timed-out mailbox is abandoned, never overwritten or reused.
// The receiving interrupt handler must not acquire shared locks.
class alignas(64) Mailbox {
public:
    constexpr Mailbox() noexcept = default;
    Mailbox(const Mailbox&) = delete;
    Mailbox& operator=(const Mailbox&) = delete;
    Mailbox(Mailbox&&) = delete;
    Mailbox& operator=(Mailbox&&) = delete;

    bool publish(uint32_t vector, uintptr_t directory, uintptr_t address,
                 uint64_t& generation) noexcept {
        if (abandoned() || !valid_vector(vector)) return false;
        const uint64_t previous = published_.load_acquire();
        if (previous == UINT64_MAX || acknowledged_.load_acquire() != previous) return false;
        if (vector == ProbeVector) {
            if (directory || address) return false;
        } else {
            constexpr uintptr_t mask = 0x000FFFFFFFFFF000ULL;
            if (!directory || (directory & mask) != directory || !address ||
                (address & 0xfffULL) || address >= 0x0000800000000000ULL) return false;
        }
        request_ = {previous + 1, vector, directory, address};
        published_.store_release(previous + 1);
        generation = previous + 1;
        return true;
    }

    // Receiver only, with interrupt nesting excluded. Publication prevents
    // modification of the request until the receiver acknowledges it.
    bool receive(uint32_t vector, Request& result) const noexcept {
        if (!valid_vector(vector)) return false;
        const uint64_t generation = published_.load_acquire();
        if (!generation || acknowledged_.load_acquire() == generation) return false;
        if (request_.generation != generation || request_.vector != vector) return false;
        result = request_;
        return true;
    }

    // Receiver only. Publish acknowledgment after the requested operation
    // and genuine Local APIC interrupt EOI have completed.
    bool acknowledge(uint32_t vector, uint64_t generation) noexcept {
        if (!valid_vector(vector) || !generation ||
            published_.load_acquire() != generation ||
            acknowledged_.load_acquire() != generation - 1) return false;
        if (request_.generation != generation || request_.vector != vector) return false;
        acknowledged_.store_release(generation);
        return true;
    }

    // Producer only. ICR delivery-idle is not remote completion.
    bool completed(uint64_t generation) const noexcept {
        return generation && !abandoned() &&
            published_.load_acquire() == generation &&
            acknowledged_.load_acquire() == generation;
    }
    void abandon() noexcept { abandoned_.store_release(1); }
    bool abandoned() const noexcept { return abandoned_.load_acquire() != 0; }
    uint64_t published_generation() const noexcept { return published_.load_acquire(); }
    uint64_t acknowledged_generation() const noexcept { return acknowledged_.load_acquire(); }
private:
    Request request_{};
    Sync::AtomicU64 published_{0};
    Sync::AtomicU64 acknowledged_{0};
    Sync::AtomicU32 abandoned_{0};
};

static_assert(alignof(Mailbox) >= 64);
static_assert(sizeof(Mailbox) % 64 == 0);

}
#endif
