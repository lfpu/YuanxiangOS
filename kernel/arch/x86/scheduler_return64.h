#ifndef YUANXIANGOS_X86_SCHEDULER_RETURN64_H
#define YUANXIANGOS_X86_SCHEDULER_RETURN64_H

#include <stdint.h>
#include <stddef.h>
#include "../../process/smp_scheduler.h"
#include "../../platform/cpu_local_context.h"

namespace YuanxiangOS::X86::SchedulerReturn64 {

using Process::Smp::DispatchTicket;
using Process::Smp::same_task;

constexpr uintptr_t MinimumAddress = 0x100000ULL;
constexpr uintptr_t MaximumAddress = 0x100000000ULL;
constexpr uintptr_t MinimumStackBytes = 4096;
constexpr uintptr_t ReturnFrameBytes = 56;

struct StackRange {
    uintptr_t bottom;
    uintptr_t top;
};

constexpr bool valid_stack(StackRange range) noexcept {
    return range.bottom >= MinimumAddress && range.top <= MaximumAddress &&
           range.top > range.bottom && !(range.bottom & 15u) && !(range.top & 15u) &&
           range.top - range.bottom >= MinimumStackBytes;
}

constexpr bool disjoint(StackRange a, StackRange b) noexcept {
    return a.top <= b.bottom || b.top <= a.bottom;
}

constexpr bool valid_return_frame(StackRange range, uintptr_t rsp) noexcept {
    return valid_stack(range) && rsp >= range.bottom && rsp <= range.top - ReturnFrameBytes &&
           (rsp & 15u) == 8u;
}

constexpr bool valid_ticket(const DispatchTicket& ticket) noexcept {
    return ticket.cpu < Process::Smp::CpuCapacity &&
           ticket.task.slot < Process::Smp::TaskCapacity &&
           ticket.task.generation && ticket.generation;
}

constexpr bool same_ticket(const DispatchTicket& a, const DispatchTicket& b) noexcept {
    return same_task(a.task, b.task) && a.cpu == b.cpu && a.generation == b.generation;
}

// Assembly-visible SysV AMD64 suspended kernel caller frame.
// The switch entry pushes RBP, RBX, R12 through R15 in that order.
struct ReturnFrame {
    uint64_t r15, r14, r13, r12, rbx, rbp, rip;
};
static_assert(sizeof(ReturnFrame) == ReturnFrameBytes);
static_assert(offsetof(ReturnFrame, rip) == 48);

// Pure owner-local return metadata. No shared locks or hardware operations.
// Actual CPU identity, CR3, IF and stack provenance must be established by
// the architecture wrapper. Never use these checks as proof of hardware state.
class alignas(64) Context {
public:
    Context() noexcept = default;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    bool prepare(uint32_t cpu, StackRange scheduler_stack) noexcept {
        if (prepared_ || cpu >= Process::Smp::CpuCapacity || !valid_stack(scheduler_stack)) return false;
        cpu_ = cpu;
        scheduler_stack_ = scheduler_stack;
        prepared_ = true;
        return true;
    }

    bool arm(uint32_t cpu, const DispatchTicket& ticket, uintptr_t directory,
             StackRange task_stack, uintptr_t saved_rsp, bool interrupts_disabled) noexcept {
        if (!prepared_ || armed_ || !interrupts_disabled || cpu != cpu_ || ticket.cpu != cpu ||
            !valid_ticket(ticket) || !Platform::CpuLocal::Context::valid_directory(directory) ||
            !valid_stack(task_stack) || !disjoint(scheduler_stack_, task_stack) ||
            !valid_return_frame(scheduler_stack_, saved_rsp)) return false;
        ticket_ = ticket;
        directory_ = directory;
        task_stack_ = task_stack;
        saved_rsp_ = saved_rsp;
        armed_ = true;
        returning_ = false;
        return true;
    }

    // Reserve exactly one return operation. The task stack must still be
    // active and the current directory must match the armed execution.
    bool begin_return(uint32_t cpu, const DispatchTicket& ticket, uintptr_t directory,
                      uintptr_t current_rsp, bool interrupts_disabled,
                      uintptr_t& destination_rsp) noexcept {
        if (!armed_ || returning_ || !interrupts_disabled || cpu != cpu_ ||
            !same_ticket(ticket_, ticket) || directory != directory_ ||
            current_rsp < task_stack_.bottom || current_rsp >= task_stack_.top ||
            !valid_return_frame(scheduler_stack_, saved_rsp_)) return false;
        returning_ = true;
        destination_rsp = saved_rsp_;
        return true;
    }

    // Called only after the hardware switch has restored the scheduler
    // stack. No task ownership may be released before this step succeeds.
    bool complete_return(uint32_t cpu, const DispatchTicket& ticket, uintptr_t current_rsp,
                         bool interrupts_disabled) noexcept {
        if (!armed_ || !returning_ || !interrupts_disabled || cpu != cpu_ ||
            !same_ticket(ticket_, ticket) || current_rsp < scheduler_stack_.bottom ||
            current_rsp >= scheduler_stack_.top) return false;
        saved_rsp_ = 0;
        directory_ = 0;
        ticket_ = {};
        task_stack_ = {};
        returning_ = false;
        armed_ = false;
        return true;
    }

    bool active() const noexcept { return armed_; }
    bool returning() const noexcept { return returning_; }

private:
    StackRange scheduler_stack_{};
    StackRange task_stack_{};
    DispatchTicket ticket_{};
    uintptr_t directory_ = 0;
    uintptr_t saved_rsp_ = 0;
    uint32_t cpu_ = UINT32_MAX;
    bool prepared_ = false;
    bool armed_ = false;
    bool returning_ = false;
};

static_assert(alignof(Context) == 64);
static_assert(sizeof(Context) % 64 == 0);

}
#endif
