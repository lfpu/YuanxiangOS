#ifndef YUANXIANGOS_SYNC_LOCK_ORDER_H
#define YUANXIANGOS_SYNC_LOCK_ORDER_H

#include <stdint.h>

namespace YuanxiangOS::Sync {

// Initial synchronization hierarchy. This is a policy for future integration,
// not a claim that existing subsystems already follow these ranks.
// Acquisitions must follow strictly increasing rank. Equal-rank acquisition,
// recursion and non-LIFO release are rejected by the validation tracker.
enum class LockRank : uint32_t {
    CpuRegistry = 10,
    Scheduler = 20,
    AddressSpace = 30,
    PhysicalMemory = 40,
    KernelHeap = 50,
    Device = 60,
    Service = 70
};

constexpr bool valid_rank(LockRank rank) noexcept {
    switch (rank) {
        case LockRank::CpuRegistry:
        case LockRank::Scheduler:
        case LockRank::AddressSpace:
        case LockRank::PhysicalMemory:
        case LockRank::KernelHeap:
        case LockRank::Device:
        case LockRank::Service:
            return true;
    }
    return false;
}

// One tracker per execution context. Never share this object across CPUs.
// External interrupt/preemption exclusion is required when accessing it.
// This tracker validates order only; it does not acquire a hardware lock.
class LockOrderTracker {
public:
    static constexpr uint32_t Capacity = 8;
    LockOrderTracker() noexcept = default;
    LockOrderTracker(const LockOrderTracker&) = delete;
    LockOrderTracker& operator=(const LockOrderTracker&) = delete;

    bool can_acquire(LockRank rank, const void* identity) const noexcept {
        if (!identity || !valid_rank(rank) || depth_ >= Capacity) return false;
        if (depth_ && static_cast<uint32_t>(rank) <=
                          static_cast<uint32_t>(held_[depth_ - 1].rank)) return false;
        for (uint32_t i = 0; i < depth_; ++i) {
            if (held_[i].identity == identity) return false;
        }
        return true;
    }
    bool record_acquire(LockRank rank, const void* identity) noexcept {
        if (!can_acquire(rank, identity)) return false;
        held_[depth_++] = {rank, identity};
        return true;
    }
    bool record_release(const void* identity) noexcept {
        if (!identity || !depth_ || held_[depth_ - 1].identity != identity) return false;
        held_[--depth_] = {};
        return true;
    }
    uint32_t depth() const noexcept { return depth_; }
    bool empty() const noexcept { return depth_ == 0; }
    bool may_block() const noexcept { return empty(); }
private:
    struct Entry {
        LockRank rank;
        const void* identity;
    };
    Entry held_[Capacity]{};
    uint32_t depth_ = 0;
};

}
#endif
