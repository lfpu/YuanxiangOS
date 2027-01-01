#ifndef YUANXIANGOS_X86_AP_USER_RETURN64_H
#define YUANXIANGOS_X86_AP_USER_RETURN64_H

#include "interrupt_frame64.h"
#include "scheduler_return64.h"
#include "../../memory/paging64.h"

namespace YuanxiangOS::X86::ApUserReturn64 {

constexpr uint64_t UserCodeSelector = 0x1b;
constexpr uint64_t UserDataSelector = 0x23;
constexpr uint64_t ForbiddenFlags = (1ULL << 8) | (1ULL << 9) | (3ULL << 12) |
    (1ULL << 14) | (1ULL << 17) | (1ULL << 18);
constexpr uintptr_t SavedKernelBytes = 7 * sizeof(uint64_t);

inline bool valid_return_stack(SchedulerReturn64::StackRange range, uintptr_t rsp) noexcept {
    return SchedulerReturn64::valid_stack(range) && rsp >= range.bottom &&
           rsp < range.top && range.top - rsp >= SavedKernelBytes && (rsp & 15u) == 8u;
}

inline bool valid_trap_frame(SchedulerReturn64::StackRange range, uintptr_t frame) noexcept {
    return SchedulerReturn64::valid_stack(range) && frame >= range.bottom &&
           frame < range.top && range.top - frame == sizeof(InterruptFrame64) &&
           (frame & 15u) == 0;
}

inline bool valid_user_frame(const InterruptFrame64& frame, uintptr_t code,
                             uintptr_t code_end, uintptr_t stack_bottom,
                             uintptr_t stack_top) noexcept {
    using namespace Memory::Paging64;
    if (!user_address(code) || code_end <= code || code_end > UserEnd ||
        !user_address(stack_bottom) || stack_top <= stack_bottom || stack_top > UserEnd ||
        (code < stack_top && stack_bottom < code_end)) return false;
    return frame.cs == UserCodeSelector && frame.ss == UserDataSelector &&
           (frame.rflags & 2u) && !(frame.rflags & ForbiddenFlags) &&
           frame.rip >= code && frame.rip < code_end &&
           frame.rsp >= stack_bottom && frame.rsp <= stack_top;
}

inline bool supported_vector(uint64_t vector) noexcept {
    return vector == 128 || vector == 6 || vector == 7 || vector == 13 || vector == 14;
}

inline bool valid_error(uint64_t vector, uint64_t error) noexcept {
    if (!supported_vector(vector)) return false;
    if (vector == 14) return (error & 4u) && !(error & ~7ULL);
    if (vector == 13) return error <= 0xffffu;
    return error == 0;
}

}
#endif
