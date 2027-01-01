#include "../../kernel/platform/apic_redirection.h"
#include <assert.h>

using namespace YuanxiangOS::Platform;

int main() {
    ApicRoute timer{2, 0, 2, false, false};
    ApicRoute keyboard{1, 0, 1, false, false};
    ApicRoute level_route{9, 0, 9, true, true};
    ApicRedirection entry{};
    assert(encode_apic_redirection(timer, 0, 32, true, entry));
    assert(entry.low == 0x00010020u && entry.high == 0);
    assert(encode_apic_redirection(keyboard, 3, 33, false, entry));
    assert(entry.low == 0x21u && entry.high == 0x03000000u);
    assert(encode_apic_redirection(level_route, 254, 41, true, entry));
    assert(entry.low == 0x0001a029u && entry.high == 0xfe000000u);
    assert(!encode_apic_redirection(timer, 255, 32, false, entry));
    assert(!encode_apic_redirection(timer, 256, 32, false, entry));
    assert(!encode_apic_redirection(timer, 0, 31, false, entry));
    assert(!encode_apic_redirection(timer, 0, 128, false, entry));
    assert(!encode_apic_redirection(timer, 0, 255, false, entry));
    timer.pin = MaxIoApicPins;
    assert(!encode_apic_redirection(timer, 0, 32, false, entry));
    uint8_t low = 0, high = 0;
    assert(redirection_registers(0, low, high) && low == 0x10 && high == 0x11);
    assert(redirection_registers(23, low, high) && low == 0x3e && high == 0x3f);
    assert(redirection_registers(119, low, high) && low == 0xfe && high == 0xff);
    assert(!redirection_registers(120, low, high));
    const ApicRedirection expected{0x10020u, 0x03000000u};
    // Delivery status and remote IRR are read-only hardware state.
    assert(redirection_matches(expected, {expected.low | (1u << 12) | (1u << 14), expected.high}));
    assert(!redirection_matches(expected, {expected.low ^ ApicRedirectionMask, expected.high}));
    assert(!redirection_matches(expected, {expected.low ^ ApicRedirectionTrigger, expected.high}));
    assert(!redirection_matches(expected, {expected.low ^ ApicRedirectionPolarity, expected.high}));
    assert(!redirection_matches(expected, {expected.low ^ (1u << 11), expected.high}));
    assert(!redirection_matches(expected, {expected.low ^ (1u << 8), expected.high}));
    assert(!redirection_matches(expected, {expected.low ^ 1u, expected.high}));
    assert(!redirection_matches(expected, {expected.low, expected.high ^ (1u << 24)}));
    return 0;
}
