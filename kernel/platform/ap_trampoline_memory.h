#ifndef YUANXIANGOS_PLATFORM_AP_TRAMPOLINE_MEMORY_H
#define YUANXIANGOS_PLATFORM_AP_TRAMPOLINE_MEMORY_H

#include <stdint.h>
#include "../multiboot.h"

namespace YuanxiangOS::Platform::ApStartup {

constexpr uint32_t TrampolinePageBytes = 4096;
constexpr uint32_t LowMemoryStart = 0x10000;
constexpr uint32_t LowMemoryEnd = 0xA0000;
constexpr uint32_t MaxMemoryMapBytes = 514u * sizeof(MultibootMemoryMapEntry);
constexpr uint32_t MaxExcludedRanges = 64;

struct ExcludedRange {
    uint64_t address;
    uint64_t bytes;
};

struct MemoryView {
    const uint8_t* map;
    uint32_t map_bytes;
    const ExcludedRange* exclusions;
    uint32_t exclusion_count;
    // Must be established by the trusted platform-specific caller.
    // Zero or unknown conventional-memory boundaries are rejected.
    uint32_t conventional_end;
    uint32_t ebda_start;
};

inline bool overlaps(uint64_t start, uint64_t end, uint64_t other, uint64_t bytes) {
    return bytes && start < other + bytes && other < end;
}

// Pure policy: no physical memory access, allocation, mapping changes or
// startup authorization. A candidate must still be exclusively claimed.
inline bool eligible_page(const MemoryView& view, uint32_t address) {
    if (!view.map || !view.map_bytes || view.map_bytes > MaxMemoryMapBytes ||
        view.exclusion_count > MaxExcludedRanges ||
        (view.exclusion_count && !view.exclusions)) return false;
    if (view.conventional_end <= LowMemoryStart || view.conventional_end > LowMemoryEnd ||
        view.ebda_start <= LowMemoryStart || view.ebda_start > LowMemoryEnd) return false;
    const uint32_t limit = view.conventional_end < view.ebda_start ? view.conventional_end : view.ebda_start;
    if (address < LowMemoryStart || address >= limit ||
        (address & (TrampolinePageBytes - 1u)) || TrampolinePageBytes > limit - address) return false;
    const uint64_t end = uint64_t(address) + TrampolinePageBytes;
    bool covered = false;
    uint32_t offset = 0;
    while (offset < view.map_bytes) {
        const uint32_t remaining = view.map_bytes - offset;
        if (remaining < sizeof(MultibootMemoryMapEntry)) return false;
        const auto* entry = reinterpret_cast<const MultibootMemoryMapEntry*>(view.map + offset);
        if (entry->size < 20 || entry->size > remaining - 4u ||
            entry->length > UINT64_MAX - entry->address) return false;
        if (overlaps(address, end, entry->address, entry->length)) {
            if (entry->type != 1u) return false;
            if (entry->address <= address && entry->address + entry->length >= end) covered = true;
        }
        offset += entry->size + 4u;
    }
    for (uint32_t i = 0; i < view.exclusion_count; ++i) {
        const auto& region = view.exclusions[i];
        if (region.bytes > UINT64_MAX - region.address ||
            overlaps(address, end, region.address, region.bytes)) return false;
    }
    return covered;
}

inline uint32_t select_candidate(const MemoryView& view) {
    for (uint32_t address = LowMemoryStart; address < LowMemoryEnd; address += TrampolinePageBytes) {
        if (eligible_page(view, address)) return address;
    }
    return 0;
}

inline bool startup_vector(uint32_t address, uint8_t& vector) {
    vector = 0;
    if (address < LowMemoryStart || address >= LowMemoryEnd ||
        (address & (TrampolinePageBytes - 1u))) return false;
    vector = static_cast<uint8_t>(address >> 12);
    return true;
}

}
#endif
