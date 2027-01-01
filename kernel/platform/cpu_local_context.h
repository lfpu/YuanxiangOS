#ifndef YUANXIANGOS_PLATFORM_CPU_LOCAL_CONTEXT_H
#define YUANXIANGOS_PLATFORM_CPU_LOCAL_CONTEXT_H

#include <stdint.h>
#include "cpu_runtime_table.h"
#include "../sync/atomic.h"
#include "../sync/lock_order.h"

namespace YuanxiangOS::Platform::CpuLocal {

// Separate execution-context storage from the BSP-owned startup table.
// A published context does not authorize scheduling, interrupts or AP startup.
constexpr uint64_t ContextMagic = 0x4752415048435055ULL;
constexpr uintptr_t DirectoryMask = 0x000FFFFFFFFFF000ULL;

struct ContextSnapshot {
    uint32_t logical_id;
    uint32_t apic_id;
    uintptr_t directory;
    uintptr_t current_context;
};

class alignas(64) Context {
public:
    Context() noexcept = default;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    Context(Context&&) = delete;
    Context& operator=(Context&&) = delete;

    // BSP-only preparation before publication. Callers must independently
    // verify CPU identity, page-table ownership and permanent storage lifetime.
    bool prepare(uint32_t logical_id, uint32_t apic_id, uintptr_t directory) noexcept {
        if (prepared_ || published() || logical_id >= CpuRuntime::MaxRuntimeCpus ||
            apic_id == UINT32_MAX || !valid_directory(directory)) return false;
        logical_id_ = logical_id;
        apic_id_ = apic_id;
        directory_ = directory;
        current_context_ = 0;
        prepared_ = true;
        return true;
    }
    bool publish() noexcept {
        if (!prepared_ || published()) return false;
        publication_.store_release(1);
        return true;
    }
    bool published() const noexcept { return publication_.load_acquire() == 1; }
    bool matches(uint32_t logical_id, uint32_t apic_id) const noexcept {
        return published() && logical_id_ == logical_id && apic_id_ == apic_id;
    }
    uint64_t magic() const noexcept { return ContextMagic; }

    // Everything below is accessible only by the owning CPU after publication.
    // No remote reader may inspect these mutable values without a later
    // synchronization protocol. Local interrupt/preemption exclusion is
    // required for updates and snapshots that must remain internally coherent.
    bool set_current(uintptr_t directory, uintptr_t current_context) noexcept {
        if (!published() || !valid_directory(directory) || !locks_.empty()) return false;
        directory_ = directory;
        current_context_ = current_context;
        return true;
    }
    bool snapshot(ContextSnapshot& result) const noexcept {
        if (!published()) return false;
        result = {logical_id_, apic_id_, directory_, current_context_};
        return true;
    }
    Sync::LockOrderTracker& locks() noexcept { return locks_; }
    static constexpr bool valid_directory(uintptr_t address) noexcept {
        return address != 0 && (address & DirectoryMask) == address;
    }
private:
    Sync::AtomicU32 publication_{0};
    uint32_t logical_id_ = CpuRuntime::InvalidCpuIndex;
    uint32_t apic_id_ = UINT32_MAX;
    bool prepared_ = false;
    uintptr_t directory_ = 0;
    uintptr_t current_context_ = 0;
    Sync::LockOrderTracker locks_;
};

// Fixed-capacity storage. There is deliberately no reset, release or reuse
// after publication because an AP may retain a pointer for the whole boot.
class Storage {
public:
    Storage() noexcept = default;
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;
    Storage(Storage&&) = delete;
    Storage& operator=(Storage&&) = delete;

    Context* slot(uint32_t logical_id) noexcept {
        return logical_id < CpuRuntime::MaxRuntimeCpus ? &slots_[logical_id] : nullptr;
    }
    const Context* slot(uint32_t logical_id) const noexcept {
        return logical_id < CpuRuntime::MaxRuntimeCpus ? &slots_[logical_id] : nullptr;
    }
private:
    Context slots_[CpuRuntime::MaxRuntimeCpus];
};

static_assert(alignof(Context) >= 64);
static_assert(sizeof(Context) % 64 == 0);

}
#endif
