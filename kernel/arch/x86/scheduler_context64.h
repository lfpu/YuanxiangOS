#ifndef YUANXIANGOS_X86_SCHEDULER_CONTEXT64_H
#define YUANXIANGOS_X86_SCHEDULER_CONTEXT64_H

#include <stdint.h>
#include <stddef.h>
#include "scheduler_return64.h"

extern "C" void scheduler_context_switch64(uintptr_t* outgoing_rsp, uintptr_t incoming_rsp);
extern "C" void scheduler_context_entry64();

namespace YuanxiangOS::X86::SchedulerContext64 {

using SchedulerReturn64::StackRange;
using SchedulerReturn64::ReturnFrame;
using Entry = void (*)(void*);

// Structural validation only. Host pointers may be above 4GiB.
// A kernel caller must additionally establish supervisor mappings,
// physical ownership, disjoint stacks, CPU identity and IRQ exclusion.
constexpr bool valid_range(StackRange range) noexcept {
    return range.bottom && range.top > range.bottom &&
           !(range.bottom & 15u) && !(range.top & 15u) &&
           range.top - range.bottom >= 4096;
}

constexpr bool valid_frame(StackRange range, uintptr_t rsp) noexcept {
    return valid_range(range) && rsp >= range.bottom &&
           rsp <= range.top - sizeof(ReturnFrame) && (rsp & 15u) == 8u;
}

// Only prepares a fresh, externally owned stack. Never call this on a
// running or suspended task. The entry must not return normally.
inline bool initialize(StackRange range, Entry entry, void* argument,
                       uintptr_t& saved_rsp) noexcept {
    if (saved_rsp || !entry || !valid_range(range)) return false;
    const uintptr_t address = range.top - sizeof(ReturnFrame);
    if (!valid_frame(range, address)) return false;
    auto* frame = reinterpret_cast<ReturnFrame*>(address);
    *frame = {};
    frame->r12 = reinterpret_cast<uintptr_t>(entry);
    frame->r13 = reinterpret_cast<uintptr_t>(argument);
    frame->rip = reinterpret_cast<uintptr_t>(&scheduler_context_entry64);
    saved_rsp = address;
    return true;
}

static_assert(sizeof(ReturnFrame) == 56);
static_assert(offsetof(ReturnFrame, r12) == 24);
static_assert(offsetof(ReturnFrame, r13) == 16);
static_assert(offsetof(ReturnFrame, rip) == 48);

}
#endif
