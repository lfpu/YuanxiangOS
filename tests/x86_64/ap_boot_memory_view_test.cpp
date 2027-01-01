#include "../../kernel/platform/ap_boot_memory_view.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    uint32_t end = 0, ebda = 0;
    assert(decode_conventional_bounds(639, 0x9fc0, end, ebda));
    assert(end == 0x9fc00 && ebda == 0x9fc00);
    assert(decode_conventional_bounds(632, 0x9e00, end, ebda));
    assert(end == 0x9e000 && ebda == 0x9e000);
    assert(!decode_conventional_bounds(640, 0x9fc0, end, ebda));
    assert(end == 0 && ebda == 0);
    assert(!decode_conventional_bounds(639, 0, end, ebda));
    assert(!decode_conventional_bounds(0, 0x9fc0, end, ebda));
    assert(!decode_conventional_bounds(65535, 0xffff, end, ebda));
    assert(!decode_conventional_bounds(64, 0x1000, end, ebda));
    std::puts("[PASS] Conventional memory and EBDA conservative boundary decoding");

    MultibootMemoryMapEntry map[] = {{20, 0, 0x9f000, 1}};
    const auto* bytes = reinterpret_cast<const uint8_t*>(map);
    BootExclusions exclusions;
    assert(exclusions.add(0, 0x10000));
    assert(exclusions.add(0x100000, 0x10000));
    assert(exclusions.count() == 0);
    assert(exclusions.add(0x10000, 4096));
    assert(exclusions.add(0x11fff, 2));
    assert(exclusions.add(0x14000, 0));
    assert(exclusions.count() == 2);
    auto view = exclusions.view(bytes, sizeof(map), 0x9f000, 0x9e000);
    assert(!eligible_page(view, 0x10000));
    assert(!eligible_page(view, 0x11000));
    assert(!eligible_page(view, 0x12000));
    assert(select_candidate(view) == 0x13000);
    std::puts("[PASS] Boot reservation clipping and cross-page exclusion");

    assert(!exclusions.add(UINT64_MAX - 1, 8));
    assert(!exclusions.valid());
    assert(!exclusions.add(0x15000, 4096));
    assert(select_candidate(exclusions.view(bytes, sizeof(map), 0x9f000, 0x9e000)) == 0);
    BootExclusions full;
    for (uint32_t i = 0; i < MaxExcludedRanges; ++i) {
        assert(full.add(LowMemoryStart + i * TrampolinePageBytes, 1));
    }
    assert(full.valid());
    assert(!full.add(0x80000, 1));
    assert(!full.valid());
    assert(select_candidate(full.view(bytes, sizeof(map), 0x9f000, 0x9e000)) == 0);
    std::puts("[PASS] Exclusion overflow and capacity failure invalidate the complete view");
    return 0;
}
