#ifndef YUANXIANGOS_PLATFORM_RUNTIME_IPI_H
#define YUANXIANGOS_PLATFORM_RUNTIME_IPI_H

#include <stdint.h>
#include "cpu_runtime_table.h"
#include "msi_vector_registry.h"
#include "clock_event.h"

namespace YuanxiangOS::Platform::RuntimeIpi {

// Reserve two dedicated fixed-delivery vectors. Hardware gates must be
// installed separately before delivery is authorized. These are not SIPIs.
constexpr uint8_t ProbeVector = 0xE0;
constexpr uint8_t TlbVector = 0xE1;
constexpr uint32_t IcrLow = 0x300;
constexpr uint32_t IcrHigh = 0x310;
constexpr uint32_t DeliveryPending = 1u << 12;
constexpr uint32_t BroadcastPhysicalId = 0xff;

constexpr bool valid_vector(uint32_t vector) noexcept {
    return vector == ProbeVector || vector == TlbVector;
}

static_assert(ProbeVector != TlbVector);
static_assert(ProbeVector > 0x7f && TlbVector > 0x7f);
static_assert(ProbeVector != 0x80 && TlbVector != 0x80);
static_assert(ProbeVector != 0xff && TlbVector != 0xff);
static_assert(ProbeVector != ClockEvent::LocalApicVector);
static_assert(TlbVector != ClockEvent::LocalApicVector);
static_assert(ProbeVector < Msi::FirstVector || ProbeVector >= Msi::FirstVector + Msi::VectorCount);
static_assert(TlbVector < Msi::FirstVector || TlbVector >= Msi::FirstVector + Msi::VectorCount);

struct Command {
    uint32_t high;
    uint32_t low;
};

constexpr bool delivery_idle(uint32_t low) noexcept {
    return low != UINT32_MAX && !(low & DeliveryPending);
}

// Restricted xAPIC fixed-delivery encoding. Only physical, directed,
// edge-triggered runtime interrupts to an independently verified receiver.
// A ready bitmap is a caller prerequisite, not a hardware readiness proof.
// No broadcast, shorthand, INIT, SIPI, NMI or arbitrary vector support.
inline bool encode(uint32_t sender_apic_id, uint32_t receiver_apic_id,
                   uint32_t receiver_index, uint32_t vector,
                   uint32_t ready_mask, Command& result) noexcept {
    constexpr uint32_t mask = (1u << CpuRuntime::MaxRuntimeCpus) - 1u;
    if (!valid_vector(vector) || receiver_index >= CpuRuntime::MaxRuntimeCpus ||
        sender_apic_id >= BroadcastPhysicalId || receiver_apic_id >= BroadcastPhysicalId ||
        sender_apic_id == receiver_apic_id || (ready_mask & ~mask) ||
        !(ready_mask & (1u << receiver_index))) return false;
    result = {receiver_apic_id << 24, vector};
    return true;
}

}
#endif
