#ifndef YUANXIANGOS_PLATFORM_MSIX_TABLE_H
#define YUANXIANGOS_PLATFORM_MSIX_TABLE_H

#include <stdint.h>
#include "msi_message.h"
#include "pci_msi_capability.h"

namespace YuanxiangOS::Platform::Msi {

constexpr uint16_t MsixEnable = 1u << 15;
constexpr uint16_t MsixFunctionMask = 1u << 14;
constexpr uint32_t MsixVectorMask = 1u;
constexpr uint16_t NoQueueVector = 0xffffu;

struct MsixTableEntry {
    uint32_t address_low;
    uint32_t address_high;
    uint32_t data;
    uint32_t vector_control;
};
static_assert(sizeof(MsixTableEntry) == 16, "MSI-X table entry layout");

// Pure encoders. No hardware access or implicit authorization.
constexpr uint16_t function_control(uint16_t original, bool enabled, bool masked) {
    return uint16_t((original & ~(MsixEnable | MsixFunctionMask)) |
                    (enabled ? MsixEnable : 0u) | (masked ? MsixFunctionMask : 0u));
}

constexpr uint32_t vector_control(uint32_t original, bool masked) {
    return (original & ~MsixVectorMask) | (masked ? MsixVectorMask : 0u);
}

constexpr bool table_entry_offset(const MsixCapability& cap, uint16_t index,
                                  uint64_t bar_bytes, uint64_t& output) {
    output = 0;
    if (!cap.offset || !cap.table_size || cap.table_size > 2048u ||
        index >= cap.table_size || cap.table_bar >= 6u || (cap.table_offset & 7u)) return false;
    const uint64_t table_bytes = uint64_t(cap.table_size) * sizeof(MsixTableEntry);
    if (cap.table_offset > bar_bytes || table_bytes > bar_bytes - cap.table_offset) return false;
    output = uint64_t(cap.table_offset) + uint64_t(index) * sizeof(MsixTableEntry);
    return true;
}

constexpr bool pending_location(const MsixCapability& cap, uint16_t index,
                                uint64_t bar_bytes, uint64_t& output, uint64_t& bit) {
    output = bit = 0;
    if (!cap.offset || !cap.table_size || cap.table_size > 2048u ||
        index >= cap.table_size || cap.pending_bar >= 6u || (cap.pending_offset & 7u)) return false;
    const uint64_t bytes = ((uint64_t(cap.table_size) + 63u) / 64u) * 8u;
    if (cap.pending_offset > bar_bytes || bytes > bar_bytes - cap.pending_offset) return false;
    output = uint64_t(cap.pending_offset) + uint64_t(index / 64u) * 8u;
    bit = 1ULL << (index % 64u);
    return true;
}

}
#endif
