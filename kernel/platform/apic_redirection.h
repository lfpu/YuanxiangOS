#ifndef YUANXIANGOS_PLATFORM_APIC_REDIRECTION_H
#define YUANXIANGOS_PLATFORM_APIC_REDIRECTION_H

#include <stdint.h>
#include "apic_topology.h"

namespace YuanxiangOS::Platform {

// IOAPIC fixed delivery, physical destination mode.
constexpr uint32_t ApicRedirectionMask = 1u << 16;
constexpr uint32_t ApicRedirectionPolarity = 1u << 13;
constexpr uint32_t ApicRedirectionTrigger = 1u << 15;
constexpr uint32_t ApicRedirectionWritableLow = 0x0001afffu;
constexpr uint32_t ApicRedirectionWritableHigh = 0xff000000u;
constexpr uint8_t ApicSpuriousVector = 0xff;

struct ApicRedirection {
    uint32_t low;
    uint32_t high;
};

// Pure encoding: no hardware access. Initial backend addresses xAPIC IDs
// excluding the 0xff physical broadcast destination.
constexpr bool encode_apic_redirection(const ApicRoute& route, uint32_t destination,
                                       uint8_t vector, bool masked, ApicRedirection& output) {
    output = {};
    if (destination >= 255u || vector < 32u || vector == ApicSpuriousVector ||
        vector == 128u || route.pin >= MaxIoApicPins) return false;
    output.low = uint32_t(vector) |
                 (route.active_low ? ApicRedirectionPolarity : 0u) |
                 (route.level_triggered ? ApicRedirectionTrigger : 0u) |
                 (masked ? ApicRedirectionMask : 0u);
    output.high = destination << 24;
    return true;
}

constexpr bool redirection_matches(const ApicRedirection& expected, const ApicRedirection& observed) {
    return ((expected.low ^ observed.low) & ApicRedirectionWritableLow) == 0 &&
           ((expected.high ^ observed.high) & ApicRedirectionWritableHigh) == 0;
}

// Verify the actual external interrupt route against an authorized
// physical BSP destination and the complete expected writable encoding.
// Delivery status and remote IRR are transient hardware-owned fields.
constexpr bool verify_bsp_redirection(const ApicRedirection& expected,
                                      const ApicRedirection& observed,
                                      uint32_t destination) noexcept {
    if (destination>=255u || observed.low==UINT32_MAX || observed.high==UINT32_MAX ||
        expected.low==UINT32_MAX || expected.high==UINT32_MAX) return false;
    constexpr uint32_t FixedPhysicalDeliveryMask=(7u<<8)|(1u<<11);
    if ((expected.low&FixedPhysicalDeliveryMask) ||
        (observed.low&FixedPhysicalDeliveryMask)) return false;
    if ((expected.high>>24)!=destination || (observed.high>>24)!=destination) return false;
    return redirection_matches(expected,observed);
}

constexpr bool redirection_registers(uint32_t pin, uint8_t& low, uint8_t& high) {
    if (pin >= MaxIoApicPins) return false;
    low = static_cast<uint8_t>(0x10u + pin * 2u);
    high = static_cast<uint8_t>(0x11u + pin * 2u);
    return true;
}

}
#endif
