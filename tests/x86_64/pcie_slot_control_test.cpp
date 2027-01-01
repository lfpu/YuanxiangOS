#include "../../kernel/platform/pcie_slot_control.h"
#include <assert.h>

using namespace YuanxiangOS::Platform::PCIeSlot;

struct Fixture {
    uint8_t bytes[256] = {};

    Fixture() {
        put16(0, 0x1b36);
        put16(2, 0x000c);
        put16(6, 0x0010);
        bytes[0x0e] = 1;
        bytes[0x34] = 0x40;
        bytes[0x40] = CapabilityId;
        put16(0x42, 0x0142);
        put32(0x54, HotplugCapable | PowerControllerPresent);
    }

    void put16(unsigned offset, uint16_t value) {
        assert(offset <= 254);
        bytes[offset] = uint8_t(value);
        bytes[offset + 1] = uint8_t(value >> 8);
    }

    void put32(unsigned offset, uint32_t value) {
        assert(offset <= 252);
        for (unsigned i = 0; i < 4; ++i)
            bytes[offset + i] = uint8_t(value >> (i * 8));
    }

    struct Reader8 {
        const Fixture* fixture;
        uint8_t operator()(unsigned offset) const {
            assert(offset < 256);
            return fixture->bytes[offset];
        }
    };

    struct Reader16 {
        const Fixture* fixture;
        uint16_t operator()(unsigned offset) const {
            assert(offset <= 254);
            return uint16_t(fixture->bytes[offset]) |
                   (uint16_t(fixture->bytes[offset + 1]) << 8);
        }
    };

    struct Reader32 {
        const Fixture* fixture;
        uint32_t operator()(unsigned offset) const {
            assert(offset <= 252);
            uint32_t value = 0;
            for (unsigned i = 0; i < 4; ++i)
                value |= uint32_t(fixture->bytes[offset + i]) << (i * 8);
            return value;
        }
    };

    bool parse(Capability& result) const {
        return discover(Reader8{this}, Reader16{this}, Reader32{this}, result);
    }
};

int main() {
    Capability capability{};
    const Fixture valid;
    assert(valid.parse(capability) && capability.offset == 0x40);
    const uint8_t invalid_pointers[] = {0x20, 0x41, 0xff, 0xfc};
    for (auto pointer : invalid_pointers) {
        Fixture f = valid;
        f.bytes[0x34] = pointer;
        if (pointer == 0xfc) f.bytes[pointer] = CapabilityId;
        assert(!f.parse(capability));
    }
    Fixture f = valid;
    f.bytes[0x41] = 0x40;
    assert(!f.parse(capability));
    f = valid;
    f.bytes[0x41] = 0x80;
    f.bytes[0x80] = 5;
    f.bytes[0x81] = 0x40;
    assert(!f.parse(capability));
    f = valid;
    f.put16(0, UINT16_MAX);
    assert(!f.parse(capability));
    f = valid;
    f.bytes[0x0e] = 0;
    assert(!f.parse(capability));
    f = valid;
    f.put16(6, 0);
    assert(!f.parse(capability));
    f = valid;
    f.put16(0x42, 0x42);
    assert(!f.parse(capability));
    f = valid;
    f.put16(0x42, 0x162);
    assert(!f.parse(capability));
    f = valid;
    f.put32(0x54, HotplugCapable);
    assert(!f.parse(capability));
    f = valid;
    f.put32(0x54, PowerControllerPresent);
    assert(!f.parse(capability));
    f = valid;
    f.put32(0x54, UINT32_MAX);
    assert(!f.parse(capability));
    // Actual QEMU Q35 observations before and after endpoint insertion.
    static_assert(!power_on_required(0x07c0, 0x0000));
    static_assert(power_on_required(0x07c0, 0x0049));
    static_assert(!power_on_required(0x03c0, 0x0049));
    static_assert(!power_on_required(UINT16_MAX, 0x0049));
    static_assert(!power_on_required(0x07c0, UINT16_MAX));
    static_assert(power_control_value(0x07c0, true) == 0x03c0);
    static_assert(removal_requested(0x03c0, 0x0041));
    static_assert(!removal_requested(0x03c0, 0x0040));
    static_assert(!removal_requested(0x07c0, 0x0041));
    static_assert(!removal_requested(0x03c0, 0x0001));
    static_assert(!removal_requested(0x03c0, 0x0043));
    static_assert(!removal_requested(UINT16_MAX, 0x0041));
    static_assert(!removal_requested(0x03c0, UINT16_MAX));
    static_assert(power_control_value(0x03c0, false) == 0x07c0);
    constexpr uint16_t original = 0x013f;
    static_assert(power_control_value(original, false) == 0x053f);
    static_assert(power_control_value(0x053f, true) == original);
    static_assert(power_control_value(UINT16_MAX, true) == 0xfbff);
    return 0;
}
