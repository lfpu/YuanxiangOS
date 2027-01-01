#include "../../kernel/platform/ap_startup_slot_payload.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    auto payload = SlotPayload::make_payload();
    for (uint32_t slot = 0; slot < SlotCount; ++slot) {
        auto* page = payload.bytes + slot * SlotBytes;
        assert(SlotPayload::valid_page(page, slot));
        if (!slot) {
            for (uint32_t i = 0; i < SlotBytes; ++i)
                assert(page[i] == static_cast<uint8_t>(0xA5u ^ i ^ (i >> 8)));
        }
        for (uint32_t other = 0; other < SlotCount; ++other)
            if (other != slot) assert(!SlotPayload::valid_page(page, other));
        page[0] ^= 1;
        assert(!SlotPayload::valid_page(page, slot));
        page[0] ^= 1;
        page[SlotBytes - 1] ^= 1;
        assert(!SlotPayload::valid_page(page, slot));
        page[SlotBytes - 1] ^= 1;
        assert(SlotPayload::valid_page(page, slot));
    }
    assert(!SlotPayload::valid_page(nullptr, 0));
    assert(!SlotPayload::valid_page(payload.bytes, SlotCount));
    std::puts("[PASS] Seven distinct loader payloads, cross-slot rejection and page corruption detection");
}
