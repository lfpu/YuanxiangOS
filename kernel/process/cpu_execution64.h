#ifndef YUANXIANGOS_PROCESS_CPU_EXECUTION64_H
#define YUANXIANGOS_PROCESS_CPU_EXECUTION64_H

#include <stdint.h>
#include "smp_scheduler.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Process::Smp {

// Permanently bound execution records. Identity and publication are
// immutable after setup. Mutable task metadata belongs to the owning CPU.
// A published execution record is not itself scheduler authorization.
template<class Task>
class CpuExecution64 {
public:
    struct alignas(64) Record {
        Task* running = nullptr;
        DispatchTicket ticket{};
    };

    CpuExecution64() = default;
    CpuExecution64(const CpuExecution64&) = delete;
    CpuExecution64& operator=(const CpuExecution64&) = delete;

    // BSP-only preparation before publication. No records may be added
    // while CPUs can resolve them. An APIC ID of zero is valid.
    bool prepare(uint32_t logical_id, uint32_t apic_id) noexcept {
        if (published_.load_acquire() || logical_id >= CpuCapacity ||
            entries_[logical_id].prepared) return false;
        for (const auto& entry : entries_)
            if (entry.prepared && entry.apic_id == apic_id) return false;
        entries_[logical_id].apic_id = apic_id;
        entries_[logical_id].prepared = true;
        prepared_mask_ |= 1u << logical_id;
        return true;
    }

    bool publish(uint32_t authorized_mask) noexcept {
        if (published_.load_acquire() || !(authorized_mask & 1u) ||
            (authorized_mask & ~prepared_mask_)) return false;
        authorized_mask_ = authorized_mask;
        published_.store_release(1);
        return true;
    }

    bool published() const noexcept { return published_.load_acquire() != 0; }

    uint32_t logical_id(uint32_t apic_id) const noexcept {
        if (!published()) return NoCpu;
        for (uint32_t id=0; id<CpuCapacity; ++id) {
            if ((authorized_mask_ & (1u << id)) && entries_[id].prepared &&
                entries_[id].apic_id == apic_id) return id;
        }
        return NoCpu;
    }

    Record* resolve(uint32_t apic_id) noexcept {
        const uint32_t id = logical_id(apic_id);
        return id == NoCpu ? nullptr : &entries_[id].record;
    }

    bool authorized(uint32_t apic_id) const noexcept {
        return logical_id(apic_id) != NoCpu;
    }

private:
    struct Entry {
        Record record{};
        uint32_t apic_id = 0;
        bool prepared = false;
    };
    Entry entries_[CpuCapacity]{};
    uint32_t prepared_mask_ = 0;
    uint32_t authorized_mask_ = 0;
    Sync::AtomicU32 published_;
};

}
#endif
