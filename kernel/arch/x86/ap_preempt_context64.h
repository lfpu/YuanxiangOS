#ifndef YUANXIANGOS_X86_AP_PREEMPT_CONTEXT64_H
#define YUANXIANGOS_X86_AP_PREEMPT_CONTEXT64_H

#include "ap_user_context64.h"
#include "../../platform/smp_timer_contract.h"

namespace YuanxiangOS::X86::ApPreemptContext64 {
constexpr uint64_t InterruptFlag=1ULL<<9;
constexpr uint64_t FixedFlags=ApUserContext64::FixedFlags|InterruptFlag;

// Separate IF-enabled policy. Do not relax the existing cooperative
// user-context validator or accept software traps as timer preemption.
inline bool capture(const InterruptFrame64& frame,UserContext64& result,
                    uintptr_t code,uintptr_t code_end,
                    uintptr_t stack_bottom,uintptr_t stack_top) noexcept {
    if (frame.int_no!=Platform::SmpTimerContract::Vector || frame.err_code ||
        !(frame.rflags&InterruptFlag)) return false;
    auto normalized=frame;
    normalized.rflags&=~InterruptFlag;
    normalized.int_no=128;
    UserContext64 saved{};
    if (!ApUserContext64::capture(normalized,saved,code,code_end,stack_bottom,stack_top)) return false;
    saved.rflags|=InterruptFlag;
    result=saved;
    return true;
}
inline bool valid(const UserContext64& context,uintptr_t code,uintptr_t code_end,
                  uintptr_t stack_bottom,uintptr_t stack_top) noexcept {
    if (!(context.rflags&InterruptFlag)) return false;
    auto normalized=context;
    normalized.rflags&=~InterruptFlag;
    return ApUserContext64::valid(normalized,code,code_end,stack_bottom,stack_top);
}
}
#endif
