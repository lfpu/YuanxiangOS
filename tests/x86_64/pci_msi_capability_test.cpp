#include "../../kernel/platform/pci_msi_capability.h"
#include <assert.h>

using namespace YuanxiangOS::Platform::Msi;

struct Fixture {
    uint8_t bytes[256]{};
    void put16(unsigned offset, uint16_t value) {
        assert(offset <= 254);
        bytes[offset] = uint8_t(value);
        bytes[offset + 1] = uint8_t(value >> 8);
    }
    void put32(unsigned offset, uint32_t value) {
        assert(offset <= 252);
        put16(offset, uint16_t(value));
        put16(offset + 2, uint16_t(value >> 16));
    }
    bool parse(Capabilities& result) const {
        const auto read8 = [this](unsigned offset) {
            assert(offset < 256);
            return bytes[offset];
        };
        const auto read16 = [&](unsigned offset) {
            return uint16_t(read8(offset) | (uint16_t(read8(offset + 1)) << 8));
        };
        const auto read32 = [&](unsigned offset) {
            return uint32_t(read16(offset)) | (uint32_t(read16(offset + 2)) << 16);
        };
        return discover(read8, read16, read32, result);
    }
    Fixture() {
        put16(0, 0x1af4);
        put16(6, 0x10);
        bytes[0x34] = 0x40;
        bytes[0x40] = MsiCapabilityId;
        bytes[0x41] = 0x80;
        put16(0x42, 0x0184);
        bytes[0x80] = MsixCapabilityId;
        put16(0x82, 3);
        put32(0x84, 0x1004);
        put32(0x88, 0x2004);
    }
};

int main() {
    const Fixture valid;
    Capabilities caps{};
    assert(valid.parse(caps));
    assert(caps.msi.offset == 0x40 && caps.msi.address64 && caps.msi.per_vector_mask);
    assert(caps.msi.message_data_offset == 0x4c);
    assert(caps.msi.mask_offset == 0x50 && caps.msi.pending_offset == 0x54);
    assert(caps.msix.offset == 0x80 && caps.msix.table_size == 4);
    assert(caps.msix.table_bar == 4 && caps.msix.pending_bar == 4);
    assert(caps.msix.table_offset == 0x1000 && caps.msix.pending_offset == 0x2000);
    assert(valid_msix_ranges(caps.msix, 0x3000, 0x3000));
    assert(!valid_msix_ranges(caps.msix, 0x2000, 0x2000));
    assert(!valid_msix_ranges(caps.msix, 0x3000, 0x4000));
    Fixture f = valid;
    f.put16(0x42, 0);
    assert(f.parse(caps) && !caps.msi.address64 && !caps.msi.per_vector_mask);
    assert(caps.msi.message_data_offset == 0x48 && !caps.msi.mask_offset);
    f.put16(0x42, 0x0100);
    assert(f.parse(caps) && caps.msi.mask_offset == 0x4c && caps.msi.pending_offset == 0x50);
    f = valid;
    f.bytes[0x81] = 0x40;
    assert(!f.parse(caps));
    assert(!caps.msi.offset && !caps.msix.offset);
    f = valid;
    f.bytes[0x34] = 0x41;
    assert(!f.parse(caps));
    f = valid;
    f.bytes[0x80] = MsiCapabilityId;
    assert(!f.parse(caps));
    f = valid;
    f.put16(0x42, 0x0070);
    assert(!f.parse(caps));
    f = valid;
    f.put16(0x42, 0x000e);
    assert(!f.parse(caps));
    f = valid;
    f.put32(0x84, 0x1006);
    assert(!f.parse(caps));
    f = valid;
    f.put32(0x88, 0x2007);
    assert(!f.parse(caps));
    f = valid;
    f.put32(0x88, 0x1024);
    assert(f.parse(caps));
    assert(!valid_msix_ranges(caps.msix, 0x3000, 0x3000));
    f = valid;
    f.put32(0x88, 0x2002);
    assert(f.parse(caps));
    assert(valid_msix_ranges(caps.msix, 0x1040, 0x2008));
    assert(!valid_msix_ranges(caps.msix, 0x103f, 0x2008));
    assert(!valid_msix_ranges(caps.msix, 0x1040, 0x2007));
    f = valid;
    f.put16(0x82, 0x07ff);
    f.put32(0x84, 4);
    f.put32(0x88, 0x8004);
    assert(f.parse(caps) && caps.msix.table_size == 2048);
    assert(valid_msix_ranges(caps.msix, 0x8100, 0x8100));
    assert(!valid_msix_ranges(caps.msix, 0x80ff, 0x80ff));
    f = valid;
    f.bytes[0x34] = 0xfc;
    f.bytes[0xfc] = MsiCapabilityId;
    assert(!f.parse(caps));
    f.bytes[0xfc] = MsixCapabilityId;
    assert(!f.parse(caps));
    f = valid;
    f.put16(0, UINT16_MAX);
    assert(!f.parse(caps));
    f = valid;
    f.put16(6, 0);
    assert(!f.parse(caps));
    f = valid;
    f.bytes[0x0e] = 1;
    assert(!f.parse(caps));
    return 0;
}
