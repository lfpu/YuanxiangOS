#ifndef YUANXIANGOS_MEMORY_ADDRESS_SPACE_ACTIVITY_H
#define YUANXIANGOS_MEMORY_ADDRESS_SPACE_ACTIVITY_H

#include <stdint.h>
#include "../platform/cpu_local_context.h"
#include "../sync/spinlock.h"

namespace YuanxiangOS::Memory::Smp {

constexpr uint32_t MaxCpus = Platform::CpuRuntime::MaxRuntimeCpus;
constexpr uint32_t ValidCpuMask = (1u << MaxCpus) - 1u;

// One lifetime-bound activity object per page-directory allocation.
// The caller must ensure that the registry, directory and this object
// remain alive throughout every operation. No object or directory reuse
// is permitted while another CPU may retain a reference.
//
// A CPU must reserve the destination before loading CR3, and remove
// itself from the previous directory only after switching away and
// completing the required local TLB invalidation. During a switch both
// directories may conservatively include that CPU.
class AddressSpaceActivity {
public:
    constexpr AddressSpaceActivity() noexcept = default;
    AddressSpaceActivity(const AddressSpaceActivity&) = delete;
    AddressSpaceActivity& operator=(const AddressSpaceActivity&) = delete;
    AddressSpaceActivity(AddressSpaceActivity&&) = delete;
    AddressSpaceActivity& operator=(AddressSpaceActivity&&) = delete;

    bool initialize(uintptr_t directory) noexcept {
        Sync::SpinGuard guard(lock_);
        if (initialized_ || !Platform::CpuLocal::Context::valid_directory(directory)) return false;
        directory_ = directory;
        initialized_ = true;
        return true;
    }

    // Reserve before CR3 activation. Entry is denied during invalidation
    // and retirement, so a captured target set cannot miss a new entrant.
    bool reserve_cpu(uint32_t id) noexcept {
        if (id >= MaxCpus) return false;
        Sync::SpinGuard guard(lock_);
        const uint32_t bit = 1u << id;
        if (!initialized_ || retired_ || invalidating_ || (active_ & bit)) return false;
        active_ |= bit;
        return true;
    }

    // Caller must prove that the CPU has switched away and can no longer
    // access stale translations. This state machine cannot prove CR3/TLB
    // hardware state by itself. Reject departures during invalidation.
    bool release_cpu(uint32_t id) noexcept {
        if (id >= MaxCpus) return false;
        Sync::SpinGuard guard(lock_);
        const uint32_t bit = 1u << id;
        if (!initialized_ || retired_ || invalidating_ || !(active_ & bit)) return false;
        active_ &= ~bit;
        return true;
    }

    struct Invalidation {
        uintptr_t directory;
        uint64_t generation;
        uint32_t targets;
    };

    // Freeze membership before editing page tables or capturing the
    // invalidation targets. Generations never wrap or get reused.
    bool begin_invalidation(Invalidation& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || retired_ || invalidating_ || generation_ == UINT64_MAX) return false;
        invalidating_ = true;
        ++generation_;
        pending_ = active_;
        result = {directory_, generation_, active_};
        return true;
    }

    // Only the owner CPU may acknowledge, and only after its actual
    // local invalidation completes. This API validates the protocol,
    // not caller identity or the execution of INVLPG/CR3 instructions.
    bool acknowledge(uint32_t id, uintptr_t directory, uint64_t generation) noexcept {
        if (id >= MaxCpus) return false;
        Sync::SpinGuard guard(lock_);
        const uint32_t bit = 1u << id;
        if (!invalidating_ || directory != directory_ || generation != generation_ ||
            !(pending_ & bit)) return false;
        pending_ &= ~bit;
        return true;
    }

    bool finish_invalidation(uint64_t generation) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!invalidating_ || generation != generation_ || pending_) return false;
        invalidating_ = false;
        return true;
    }

    // Irreversible retirement. An incomplete shootdown must retain the
    // lifetime-bound resources; there is deliberately no force-finish API.
    bool retire() noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || retired_ || invalidating_ || active_) return false;
        retired_ = true;
        return true;
    }

    struct Snapshot {
        uintptr_t directory;
        uint64_t generation;
        uint32_t active;
        uint32_t pending;
        bool invalidating;
        bool retired;
    };

    bool snapshot(Snapshot& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_) return false;
        result = {directory_, generation_, active_, pending_, invalidating_, retired_};
        return true;
    }
private:
    Sync::SpinLock lock_;
    uintptr_t directory_ = 0;
    uint64_t generation_ = 0;
    uint32_t active_ = 0;
    uint32_t pending_ = 0;
    bool initialized_ = false;
    bool invalidating_ = false;
    bool retired_ = false;
};

// Integration constraint: these methods are short nonblocking critical
// sections, but their callers must provide local interrupt exclusion if
// an interrupt handler can access the same object. Never wait for an IPI
// acknowledgment while holding the internal lock. Page-table edits,
// directory lifetime and frame reclamation need an external protocol.

}
#endif
