#ifndef YUANXIANGOS_X86_SCHEDULER_FPU_SWITCH64_H
#define YUANXIANGOS_X86_SCHEDULER_FPU_SWITCH64_H

#include "scheduler_context64.h"
#include "fpu_context64.h"

extern "C" void scheduler_fpu_switch64(uintptr_t* outgoing_rsp,
    uintptr_t incoming_rsp, YuanxiangOS::X86::FpuContext64::Image* outgoing_fpu,
    const YuanxiangOS::X86::FpuContext64::Image* incoming_fpu);

namespace YuanxiangOS::X86::SchedulerFpu64 {
namespace F = FpuContext64;
namespace C = SchedulerContext64;

struct alignas(16) Context {
    uintptr_t saved_rsp = 0;
    F::Image floating_point;
};

// Structural validation only. The scheduler must additionally establish
// hardware compatibility, private mappings and exclusive context ownership.
inline bool valid(const Context& context, C::StackRange range,
                  uint32_t trusted_mask) noexcept {
    return C::valid_frame(range, context.saved_rsp) &&
           F::valid_image(context.floating_point, trusted_mask);
}

inline bool initialize(Context& context, C::StackRange range,
                       C::Entry entry, void* argument, uint32_t trusted_mask) noexcept {
    if (context.saved_rsp || !F::valid_mask(trusted_mask)) return false;
    if (!C::initialize(range, entry, argument, context.saved_rsp)) return false;
    return F::initialize(context.floating_point, trusted_mask);
}

// No context publication takes place here. The caller may release the
// outgoing task only after control returns on its own scheduler stack.
inline bool transfer(Context& outgoing, const Context& incoming,
                     C::StackRange incoming_range, uint32_t trusted_mask) noexcept {
    if (&outgoing == &incoming || !valid(incoming, incoming_range, trusted_mask)) return false;
    scheduler_fpu_switch64(&outgoing.saved_rsp, incoming.saved_rsp,
                           &outgoing.floating_point, &incoming.floating_point);
    return true;
}

}
#endif
