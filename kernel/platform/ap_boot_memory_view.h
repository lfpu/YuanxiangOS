#ifndef YUANXIANGOS_PLATFORM_AP_BOOT_MEMORY_VIEW_H
#define YUANXIANGOS_PLATFORM_AP_BOOT_MEMORY_VIEW_H

#include "ap_trampoline_memory.h"

namespace YuanxiangOS::Platform::ApStartup {

// Derive conventional-memory bounds from a validated snapshot of the
// legacy BIOS Data Area, rather than assuming a fixed EBDA location.
// A missing or inconsistent snapshot intentionally disables AP startup.
inline bool decode_conventional_bounds(uint16_t conventional_kib,
                                       uint16_t ebda_segment,
                                       uint32_t& conventional_end,
                                       uint32_t& ebda_start) {
    conventional_end = 0;
    ebda_start = 0;
    const uint32_t end = uint32_t(conventional_kib) * 1024u;
    const uint32_t ebda = uint32_t(ebda_segment) << 4;
    if (end <= LowMemoryStart || end > LowMemoryEnd ||
        ebda <= LowMemoryStart || ebda >= LowMemoryEnd ||
        end > ebda) return false;
    conventional_end = end;
    ebda_start = ebda;
    return true;
}

// Fixed-capacity exclusion list, owned by the BSP. Once construction
// fails, the list cannot authorize any candidate until rebuilt.
class BootExclusions {
public:
    bool add(uint64_t address, uint64_t bytes) {
        if (!valid_) return false;
        if (!bytes) return true;
        if (bytes > UINT64_MAX - address) {
            valid_ = false;
            return false;
        }
        // Regions wholly outside the candidate window cannot affect it.
        if (address >= LowMemoryEnd || address + bytes <= LowMemoryStart) return true;
        if (count_ == MaxExcludedRanges) {
            valid_ = false;
            return false;
        }
        entries_[count_++] = {address, bytes};
        return true;
    }

    bool valid() const { return valid_; }
    uint32_t count() const { return count_; }
    const ExcludedRange* data() const { return entries_; }

    MemoryView view(const uint8_t* map, uint32_t bytes,
                    uint32_t conventional_end, uint32_t ebda_start) const {
        if (!valid_) return {};
        return {map, bytes, entries_, count_, conventional_end, ebda_start};
    }

private:
    ExcludedRange entries_[MaxExcludedRanges]{};
    uint32_t count_ = 0;
    bool valid_ = true;
};

}
#endif
