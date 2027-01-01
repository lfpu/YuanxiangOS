#ifndef YUANXIANGOS_PLATFORM_APIC_TIMER_OWNERSHIP_H
#define YUANXIANGOS_PLATFORM_APIC_TIMER_OWNERSHIP_H
#include "apic_timer_encoding.h"

namespace YuanxiangOS::Platform::ApicTimerOwnership {
namespace Encoding = ApicTimerEncoding;

// This predicate checks register state only. The caller must separately
// establish active controller ownership and validate pending interrupts.
constexpr bool eligible_for_explicit_takeover(uint32_t lvt, uint32_t divide,
                                              uint32_t initial, uint32_t current) {
    if (lvt == UINT32_MAX || divide == UINT32_MAX ||
        !(lvt & Encoding::Mask) ||
        (lvt & Encoding::TscDeadline) ||
        (lvt & (1u << 12)) ||
        (divide & ~Encoding::DivideWritable)) return false;
    if (!initial && current) return false;
    if (current > initial) return false;
    return true;
}

constexpr bool stopped(uint32_t lvt, uint32_t divide, uint32_t initial, uint32_t current) {
    return eligible_for_explicit_takeover(lvt, divide, initial, current) &&
           !(lvt & Encoding::Periodic) && initial == 0 && current == 0;
}

// Actual firmware state observed in QEMU UEFI x64. It is eligible for
// explicit takeover but is not yet stopped or ready for calibration.
static_assert(eligible_for_explicit_takeover(0x00030020u, 0x0bu, 10000000u, 0x000e0010u));
static_assert(eligible_for_explicit_takeover(0x00030020u, 0x0bu, 10000000u, 0x00474febu));
static_assert(!stopped(0x00030020u, 0x0bu, 10000000u, 0x000e0010u));
static_assert(stopped(0x00010040u, 0x03u, 0, 0));
static_assert(!stopped(0x00030040u, 0x03u, 0, 0));
static_assert(eligible_for_explicit_takeover(0x00010040u, 0x03u, UINT32_MAX, UINT32_MAX));
static_assert(!eligible_for_explicit_takeover(0x00020020u, 0x0bu, 10000000u, 1));
static_assert(!eligible_for_explicit_takeover(0x00050040u, 0x03u, 0, 0));
static_assert(!eligible_for_explicit_takeover(0x00070040u, 0x03u, 0, 0));
static_assert(!eligible_for_explicit_takeover(0x00011040u, 0x03u, 0, 0));
static_assert(!eligible_for_explicit_takeover(UINT32_MAX, 0x03u, 0, 0));
static_assert(!eligible_for_explicit_takeover(0x00010040u, UINT32_MAX, 0, 0));
static_assert(!eligible_for_explicit_takeover(0x00010040u, 0x04u, 0, 0));
static_assert(!eligible_for_explicit_takeover(0x00010040u, 0x03u, 0, 1));
static_assert(!eligible_for_explicit_takeover(0x00010040u, 0x03u, 10, 11));

}
#endif
