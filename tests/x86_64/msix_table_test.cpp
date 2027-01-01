#include "../../kernel/platform/msix_table.h"
#include <assert.h>

using namespace YuanxiangOS::Platform::Msi;

int main() {
    static_assert(function_control(3, true, true) == 0xc003);
    static_assert(function_control(0xc003, true, false) == 0x8003);
    static_assert(function_control(0x8003, false, true) == 0x4003);
    static_assert(function_control(0xc003, false, false) == 3);
    static_assert(vector_control(0x12345678, true) == 0x12345679);
    static_assert(vector_control(0x12345679, false) == 0x12345678);
    const MsixCapability cap{0x80, 3, 4, 1, 1, 0x1000, 0x2000};
    uint64_t offset = 0, bit = 0;
    assert(valid_msix_ranges(cap, 0x3000, 0x3000));
    for (uint16_t i = 0; i < 4; ++i) {
        assert(table_entry_offset(cap, i, 0x3000, offset));
        assert(offset == 0x1000u + uint64_t(i) * 16u);
        assert(pending_location(cap, i, 0x3000, offset, bit));
        assert(offset == 0x2000 && bit == (1ULL << i));
    }
    assert(!table_entry_offset(cap, 4, 0x3000, offset));
    assert(!table_entry_offset(cap, NoQueueVector, 0x3000, offset));
    assert(!table_entry_offset(cap, 0, 0x103f, offset));
    assert(table_entry_offset(cap, 3, 0x1040, offset));
    assert(!pending_location(cap, 0, 0x2007, offset, bit));
    assert(pending_location(cap, 3, 0x2008, offset, bit));
    assert(!pending_location(cap, 4, 0x3000, offset, bit));
    MsixCapability large{0x80, 0x7ff, 2048, 4, 4, 0, 0x8000};
    assert(valid_msix_ranges(large, 0x8100, 0x8100));
    assert(table_entry_offset(large, 2047, 0x8100, offset) && offset == 0x7ff0);
    assert(pending_location(large, 63, 0x8100, offset, bit));
    assert(offset == 0x8000 && bit == (1ULL << 63));
    assert(pending_location(large, 64, 0x8100, offset, bit));
    assert(offset == 0x8008 && bit == 1);
    assert(pending_location(large, 2047, 0x8100, offset, bit));
    assert(offset == 0x80f8 && bit == (1ULL << 63));
    large.table_size = 2049;
    assert(!table_entry_offset(large, 0, UINT64_MAX, offset));
    assert(!pending_location(large, 0, UINT64_MAX, offset, bit));
    auto invalid = cap;
    invalid.table_offset = 0x1001;
    assert(!table_entry_offset(invalid, 0, 0x3000, offset));
    invalid = cap;
    invalid.pending_bar = 6;
    assert(!pending_location(invalid, 0, 0x3000, offset, bit));
    invalid = cap;
    invalid.table_size = 0;
    assert(!table_entry_offset(invalid, 0, 0x3000, offset));
    assert(!pending_location(invalid, 0, 0x3000, offset, bit));
    return 0;
}
