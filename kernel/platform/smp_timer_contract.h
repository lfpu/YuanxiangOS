#ifndef YUANXIANGOS_PLATFORM_SMP_TIMER_CONTRACT_H
#define YUANXIANGOS_PLATFORM_SMP_TIMER_CONTRACT_H

#include "apic_timer_encoding.h"
#include "runtime_ipi.h"

namespace YuanxiangOS::Platform::SmpTimerContract {
namespace E = ApicTimerEncoding;
constexpr uint32_t Vector = 0xe2;
constexpr uint32_t Divisor = E::encode_divisor(16);
constexpr uint32_t Masked = E::encode_lvt(Vector,true,false);
constexpr uint32_t Armed = E::encode_lvt(Vector,false,false);
constexpr uint32_t InitialCount = 62500;
static_assert(E::valid_vector(Vector));
static_assert(Vector != RuntimeIpi::ProbeVector && Vector != RuntimeIpi::TlbVector);
static_assert(Vector != ClockEvent::LocalApicVector);
static_assert(Vector < Msi::FirstVector || Vector >= Msi::FirstVector + Msi::VectorCount);

struct Snapshot {
    uint32_t lvt;
    uint32_t divide;
    uint32_t initial;
    uint32_t current;
};

constexpr bool eligible(const Snapshot& value) noexcept {
    return value.lvt != E::Invalid && value.divide != E::Invalid &&
           (value.lvt & E::Mask) && !(value.lvt & E::TscDeadline) &&
           !(value.divide & ~E::DivideWritable) && !value.initial && !value.current;
}
constexpr bool stopped(const Snapshot& value) noexcept {
    return E::lvt_matches(Masked,value.lvt) && value.divide == Divisor &&
           !value.initial && !value.current;
}
constexpr bool armed(const Snapshot& value) noexcept {
    // Zero current count is allowed: expiry may already be pending while IF=0.
    // Only an actual ISR observation proves interrupt delivery.
    return E::lvt_matches(Armed,value.lvt) && value.divide == Divisor &&
           value.initial == InitialCount && value.current <= InitialCount;
}
constexpr bool restored(const Snapshot& original,const Snapshot& actual) noexcept {
    return eligible(original) && E::lvt_matches(original.lvt,actual.lvt) &&
           original.divide == actual.divide && !actual.initial && !actual.current;
}
}
#endif
