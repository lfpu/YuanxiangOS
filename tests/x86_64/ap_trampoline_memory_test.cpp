#include "../../kernel/platform/ap_trampoline_memory.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    MultibootMemoryMapEntry map[3] = {
        {20, 0, 0x9f000, 1},
        {20, 0x10000, 0x1000, 2},
        {20, 0x9f000, 0x61000, 2}
    };
    ExcludedRange exclusions[3] = {
        {0x11000, 0x1000},
        {0x12fff, 1},
        {0x14000, 0x1000}
    };
    MemoryView view{reinterpret_cast<const uint8_t*>(map), sizeof(map), exclusions, 3, 0x9f000, 0x9e000};
    assert(!eligible_page(view, 0));
    assert(!eligible_page(view, 0x8000));
    assert(!eligible_page(view, 0x10001));
    assert(!eligible_page(view, 0x10000));
    assert(!eligible_page(view, 0x11000));
    assert(!eligible_page(view, 0x12000));
    assert(eligible_page(view, 0x13000));
    assert(!eligible_page(view, 0x14000));
    assert(eligible_page(view, 0x9d000));
    assert(!eligible_page(view, 0x9e000));
    assert(!eligible_page(view, 0xa0000));
    assert(select_candidate(view) == 0x13000);
    std::puts("[PASS] Firmware RAM coverage, reserved overlaps, explicit exclusions and EBDA boundary");

    view.ebda_start = 0;
    assert(select_candidate(view) == 0);
    view.ebda_start = 0x9e000;
    view.conventional_end = 0;
    assert(select_candidate(view) == 0);
    view.conventional_end = 0x9f000;
    view.map_bytes = sizeof(map) - 1;
    assert(select_candidate(view) == 0);
    view.map_bytes = sizeof(map);
    map[2].size = UINT32_MAX;
    assert(select_candidate(view) == 0);
    map[2].size = 20;
    map[2].address = UINT64_MAX - 10;
    map[2].length = 20;
    assert(select_candidate(view) == 0);
    map[2] = {20, 0x9f000, 0x61000, 2};
    exclusions[2] = {UINT64_MAX - 10, 20};
    assert(select_candidate(view) == 0);
    exclusions[2] = {0x14000, 0x1000};
    view.exclusion_count = MaxExcludedRanges + 1;
    assert(select_candidate(view) == 0);
    view.exclusion_count = 3;
    std::puts("[PASS] Missing platform boundaries, malformed memory map and arithmetic overflow rejection");

    for (uint32_t type = 2; type <= 7; ++type) {
        map[1] = {20, 0x13800, 1, type};
        assert(!eligible_page(view, 0x13000));
    }
    map[1] = {20, 0x10000, 0x1000, 2};
    map[0].length = 0x13800;
    assert(!eligible_page(view, 0x13000));
    map[0].type = 2;
    assert(select_candidate(view) == 0);
    std::puts("[PASS] All non-available memory types and incomplete page coverage rejected");

    for (uint32_t address = LowMemoryStart; address < LowMemoryEnd; address += TrampolinePageBytes) {
        uint8_t vector = 0;
        assert(startup_vector(address, vector));
        assert((uint32_t(vector) << 12) == address);
    }
    uint8_t vector = 0xff;
    assert(!startup_vector(0, vector) && vector == 0);
    assert(!startup_vector(0x13001, vector));
    assert(!startup_vector(0xa0000, vector));
    assert(!startup_vector(0x100000, vector));
    std::puts("[PASS] Bounded SIPI vector encoding for every permitted page address");
    return 0;
}
