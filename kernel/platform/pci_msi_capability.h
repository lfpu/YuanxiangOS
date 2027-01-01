#ifndef YUANXIANGOS_PLATFORM_PCI_MSI_CAPABILITY_H
#define YUANXIANGOS_PLATFORM_PCI_MSI_CAPABILITY_H

#include <stdint.h>

namespace YuanxiangOS::Platform::Msi {

constexpr uint8_t MsiCapabilityId = 0x05;
constexpr uint8_t MsixCapabilityId = 0x11;

struct Capability {
    uint8_t offset;
    uint16_t control;
    uint8_t message_data_offset;
    uint8_t mask_offset;
    uint8_t pending_offset;
    bool address64;
    bool per_vector_mask;
};

struct MsixCapability {
    uint8_t offset;
    uint16_t control;
    uint16_t table_size;
    uint8_t table_bar;
    uint8_t pending_bar;
    uint32_t table_offset;
    uint32_t pending_offset;
};

struct Capabilities {
    Capability msi;
    MsixCapability msix;
};

// Read-only conventional PCI capability traversal for endpoint devices.
// A successful parse is not permission to enable either interrupt mode.
template<class Read8, class Read16, class Read32>
bool discover(Read8 read8, Read16 read16, Read32 read32, Capabilities& output) {
    output = {};
    const uint16_t vendor = read16(0);
    if (!vendor || vendor == UINT16_MAX || (read8(0x0e) & 0x7fu)) return false;
    if (!(read16(6) & 0x10u)) return false;
    Capabilities found{};
    uint64_t visited = 0;
    uint8_t pointer = read8(0x34);
    while (pointer) {
        if (pointer < 0x40 || pointer > 0xfc || (pointer & 3u)) return false;
        const uint64_t bit = 1ULL << (pointer / 4u);
        if (visited & bit) return false;
        visited |= bit;
        const uint8_t id = read8(pointer);
        if (id == MsiCapabilityId) {
            if (found.msi.offset) return false;
            const uint16_t control = read16(pointer + 2u);
            if (control == UINT16_MAX) return false;
            const unsigned capable = (control >> 1u) & 7u;
            const unsigned enabled = (control >> 4u) & 7u;
            if (capable > 5u || enabled > capable) return false;
            const bool wide = (control & 0x80u) != 0;
            const bool mask = (control & 0x100u) != 0;
            const unsigned data = pointer + (wide ? 12u : 8u);
            const unsigned mask_reg = pointer + (wide ? 16u : 12u);
            const unsigned extent = mask ? mask_reg + 8u : data + 2u;
            if (extent > 256u) return false;
            found.msi = {pointer, control, uint8_t(data),
                         uint8_t(mask ? mask_reg : 0u),
                         uint8_t(mask ? mask_reg + 4u : 0u), wide, mask};
        } else if (id == MsixCapabilityId) {
            if (found.msix.offset || pointer > 0xf4) return false;
            const uint16_t control = read16(pointer + 2u);
            const uint32_t table = read32(pointer + 4u);
            const uint32_t pending = read32(pointer + 8u);
            if (control == UINT16_MAX || table == UINT32_MAX || pending == UINT32_MAX ||
                (table & 7u) >= 6u || (pending & 7u) >= 6u) return false;
            found.msix = {pointer, control, uint16_t((control & 0x7ffu) + 1u),
                          uint8_t(table & 7u), uint8_t(pending & 7u),
                          table & ~7u, pending & ~7u};
        }
        pointer = read8(pointer + 1u);
    }
    if (!found.msi.offset && !found.msix.offset) return false;
    output = found;
    return true;
}

// Validate table/PBA extents against independently established BAR sizes.
// The caller must verify actual BAR type, ownership and MMIO mapping.
constexpr bool valid_msix_ranges(const MsixCapability& cap, uint64_t table_bar_bytes,
                                 uint64_t pending_bar_bytes) {
    if (!cap.offset || !cap.table_size || cap.table_size > 2048u ||
        cap.table_bar >= 6u || cap.pending_bar >= 6u ||
        (cap.table_offset & 7u) || (cap.pending_offset & 7u)) return false;
    const uint64_t table_bytes = uint64_t(cap.table_size) * 16u;
    const uint64_t pending_bytes = ((uint64_t(cap.table_size) + 63u) / 64u) * 8u;
    if (cap.table_offset > table_bar_bytes || table_bytes > table_bar_bytes - cap.table_offset ||
        cap.pending_offset > pending_bar_bytes || pending_bytes > pending_bar_bytes - cap.pending_offset) return false;
    if (cap.table_bar == cap.pending_bar) {
        if (table_bar_bytes != pending_bar_bytes) return false;
        if (uint64_t(cap.table_offset) < uint64_t(cap.pending_offset) + pending_bytes &&
            uint64_t(cap.pending_offset) < uint64_t(cap.table_offset) + table_bytes) return false;
    }
    return true;
}

}
#endif
