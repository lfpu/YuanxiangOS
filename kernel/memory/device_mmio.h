#ifndef YUANXIANGOS_DEVICE_MMIO_H
#define YUANXIANGOS_DEVICE_MMIO_H

#include "physical_memory.h"
#include "virtual_memory.h"

#if defined(__x86_64__)
namespace YuanxiangOS::Memory {

// Validate an already assigned device resource without changing mappings
// or dereferencing device registers. This is not a PCI resource allocator.
inline bool validate_device_mmio(uint64_t address, uint64_t bytes) {
    constexpr uint64_t limit = 0x100000000ULL;
    if (address < 0x100000ULL || address >= limit || !bytes ||
        bytes > limit - address) return false;
    if (!PhysicalMemory::reserved_range(address, bytes)) return false;
    const uint64_t first = address & ~0xfffULL;
    const uint64_t last = (address + bytes - 1ULL) & ~0xfffULL;
    for (uint64_t page = first; page <= last; page += PageSize) {
        if (!VirtualMemory::mmio_mapping(static_cast<uintptr_t>(page))) return false;
    }
    return true;
}

}
#endif
#endif
