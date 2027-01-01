#ifndef YUANXIANGOS_PLATFORM_RTC_ACCESS_POLICY_H
#define YUANXIANGOS_PLATFORM_RTC_ACCESS_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Platform::RtcAccess {

// CMOS index port also controls NMI masking. IRQ exclusion alone is
// insufficient: require explicit ownership of the index/NMI state.
struct Authorization {
    bool firmware_valid = false;
    bool legacy_cmos = false;
    bool bsp_context = false;
    bool exclusive_owner = false;
    bool selector_state_known = false;
    uint8_t century_register = 0;
    uint8_t saved_selector = 0;
};

constexpr bool permitted(const Authorization& auth) {
    return auth.firmware_valid && auth.legacy_cmos && auth.bsp_context &&
           auth.exclusive_owner && auth.selector_state_known &&
           auth.century_register >= 0x0eu && auth.century_register <= 0x7fu;
}

constexpr bool readable(uint8_t index, uint8_t century) {
    if (century < 0x0e || century > 0x7f) return false;
    switch (index) {
        case 0x00: case 0x02: case 0x04: case 0x07:
        case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0d:
            return true;
        default: return index == century;
    }
}

// Never read status C: reading it acknowledges pending RTC interrupts.
// Preserve the explicitly known NMI mask on every selector operation.
constexpr bool select(const Authorization& auth, uint8_t index, uint8_t& output) {
    output = 0;
    if (!permitted(auth) || !readable(index, auth.century_register)) return false;
    output = static_cast<uint8_t>((auth.saved_selector & 0x80u) | index);
    return true;
}

}
#endif
