#ifndef YUANXIANGOS_X86_PROCESS_RETURN_SLOTS64_H
#define YUANXIANGOS_X86_PROCESS_RETURN_SLOTS64_H

#include <stdint.h>
#include "scheduler_return64.h"

namespace YuanxiangOS::X86::ProcessReturnSlots64 {

using SchedulerReturn64::StackRange;
constexpr uint32_t Capacity = Process::Smp::CpuCapacity;

// Owner-local, single-use return record. CPU identity and IRQ exclusion
// must be proved by the architecture wrapper before accessing a slot.
// A published slot never moves or changes its physical owner.
class alignas(64) Slot {
public:
    bool prepare(uint32_t apic_id, StackRange scheduler) noexcept {
        if (prepared_ || !SchedulerReturn64::valid_stack(scheduler)) return false;
        apic_id_ = apic_id;
        scheduler_ = scheduler;
        prepared_ = true;
        return true;
    }

    bool matches(uint32_t apic_id) const noexcept {
        return prepared_ && apic_id_ == apic_id;
    }

    bool arm(uint32_t apic_id, uintptr_t directory, StackRange trap,
             uintptr_t rsp, bool irq_disabled) noexcept {
        if (!matches(apic_id) || armed_ || returning_ || !irq_disabled ||
            !Platform::CpuLocal::Context::valid_directory(directory) ||
            !SchedulerReturn64::valid_stack(trap) ||
            !SchedulerReturn64::disjoint(scheduler_, trap) ||
            !SchedulerReturn64::valid_return_frame(scheduler_, rsp)) return false;
        directory_ = directory;
        trap_ = trap;
        rsp_ = rsp;
        armed_ = true;
        return true;
    }

    bool consume(uint32_t apic_id, uintptr_t directory, uintptr_t trap_frame,
                 uintptr_t frame_bytes, bool irq_disabled,
                 uintptr_t& result) noexcept {
        result = 0;
        if (!matches(apic_id) || !armed_ || returning_ || !irq_disabled ||
            directory != directory_ || !frame_bytes ||
            trap_frame < trap_.bottom || trap_frame >= trap_.top ||
            frame_bytes > trap_.top-trap_frame ||
            !SchedulerReturn64::valid_return_frame(scheduler_, rsp_)) return false;
        returning_ = true;
        result = rsp_;
        return true;
    }

    bool finish(uint32_t apic_id, uintptr_t current_rsp, bool irq_disabled) noexcept {
        if (!matches(apic_id) || !irq_disabled || !armed_ || !returning_ ||
            current_rsp < scheduler_.bottom || current_rsp >= scheduler_.top) return false;
        directory_ = 0;
        rsp_ = 0;
        trap_ = {};
        armed_ = false;
        returning_ = false;
        return true;
    }

    bool active() const noexcept { return armed_; }
    bool returning() const noexcept { return returning_; }

private:
    StackRange scheduler_{};
    StackRange trap_{};
    uintptr_t directory_ = 0;
    uintptr_t rsp_ = 0;
    uint32_t apic_id_ = 0;
    bool prepared_ = false;
    bool armed_ = false;
    bool returning_ = false;
};

static_assert(alignof(Slot) == 64);
static_assert(sizeof(Slot) % 64 == 0);

}
#endif
