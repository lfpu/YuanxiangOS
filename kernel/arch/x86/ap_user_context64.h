#ifndef YUANXIANGOS_X86_AP_USER_CONTEXT64_H
#define YUANXIANGOS_X86_AP_USER_CONTEXT64_H

#include "ap_user_return64.h"

namespace YuanxiangOS::X86::ApUserContext64 {

// Must match the restricted IRETQ entry policy. RF is deliberately not
// propagated, and interrupts remain disabled in this acceptance profile.
constexpr uint64_t SavedFlagsMask = 0x00000cd5ULL;
constexpr uint64_t FixedFlags = 2;

inline uint64_t sanitize_flags(uint64_t flags) noexcept {
    return (flags & SavedFlagsMask) | FixedFlags;
}

// Explicitly transfer every integer register. Never retain a pointer to
// the source CPU's interrupt frame or private exception stack.
inline bool capture(const InterruptFrame64& frame, UserContext64& result,
                    uintptr_t code, uintptr_t code_end,
                    uintptr_t stack_bottom, uintptr_t stack_top) noexcept {
    if (frame.int_no != 128 || frame.err_code ||
        !ApUserReturn64::valid_user_frame(frame, code, code_end, stack_bottom, stack_top)) return false;
    result = {frame.r15, frame.r14, frame.r13, frame.r12,
              frame.r11, frame.r10, frame.r9, frame.r8,
              frame.rdi, frame.rsi, frame.rbp, frame.rbx,
              frame.rdx, frame.rcx, frame.rax,
              frame.rip, frame.rsp, sanitize_flags(frame.rflags)};
    return true;
}

inline bool valid(const UserContext64& context, uintptr_t code, uintptr_t code_end,
                  uintptr_t stack_bottom, uintptr_t stack_top) noexcept {
    if (context.rflags != sanitize_flags(context.rflags)) return false;
    InterruptFrame64 frame{};
    frame.cs = ApUserReturn64::UserCodeSelector;
    frame.ss = ApUserReturn64::UserDataSelector;
    frame.rip = context.rip;
    frame.rsp = context.rsp;
    frame.rflags = context.rflags;
    return ApUserReturn64::valid_user_frame(frame, code, code_end, stack_bottom, stack_top);
}

}
#endif
