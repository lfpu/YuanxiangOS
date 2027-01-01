#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_SLOT_PAYLOAD_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_SLOT_PAYLOAD_H

#include <stdint.h>
#include "ap_startup_slots.h"

namespace YuanxiangOS::Platform::ApStartup::SlotPayload {

constexpr uint32_t TotalBytes = SlotCount * SlotBytes;
static_assert(TotalBytes == 28672);

// Every dedicated loader page has its own deterministic payload. A page
// copied from another slot must fail delivery validation.
constexpr uint8_t expected_byte(uint32_t slot, uint32_t offset) {
    return static_cast<uint8_t>(0xA5u ^ offset ^ (offset >> 8) ^ (slot * 0x1Du));
}

struct alignas(SlotBytes) Payload {
    uint8_t bytes[TotalBytes];
};

constexpr Payload make_payload() {
    Payload result{};
    for (uint32_t slot = 0; slot < SlotCount; ++slot)
        for (uint32_t offset = 0; offset < SlotBytes; ++offset)
            result.bytes[slot * SlotBytes + offset] = expected_byte(slot, offset);
    return result;
}

inline bool valid_page(const volatile uint8_t* data, uint32_t slot) {
    if (!data || slot >= SlotCount) return false;
    for (uint32_t offset = 0; offset < SlotBytes; ++offset)
        if (data[offset] != expected_byte(slot, offset)) return false;
    return true;
}

static_assert(sizeof(Payload) == TotalBytes);
static_assert(alignof(Payload) == SlotBytes);

}
#endif
