#ifndef YUANXIANGOS_X86_AP_FPU_PREEMPT_STATE64_H
#define YUANXIANGOS_X86_AP_FPU_PREEMPT_STATE64_H

#include "fpu_context64.h"

namespace YuanxiangOS::X86::ApFpuPreemptState64 {
namespace F=FpuContext64;
constexpr uint32_t Xmm0=160;
constexpr uint32_t Xmm15=160+15*16;

// Derive the expected live user image from the original immutable image.
// The payload applies one XOR per iteration. A trap immediately after
// INC but before PXOR has one fewer completed floating-point operation.
inline bool expected(const F::Image& initial,uint64_t progress,bool before_xor,
                     uint32_t trusted_mask,F::Image& result) noexcept {
    if (!F::valid_image(initial,trusted_mask) || (before_xor && !progress)) return false;
    result=initial;
    const uint64_t executed=progress-(before_xor ? 1u : 0u);
    if (executed&1u) {
        for (uint32_t i=0;i<16;++i)
            result.bytes[Xmm0+i]^=initial.bytes[Xmm15+i];
    }
    return true;
}

}
#endif
