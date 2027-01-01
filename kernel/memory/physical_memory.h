#ifndef YUANXIANGOS_PHYSICAL_MEMORY_H
#define YUANXIANGOS_PHYSICAL_MEMORY_H

#include <stdint.h>
#include "../multiboot.h"

namespace YuanxiangOS {
namespace Memory {

constexpr uint32_t PageSize = 4096;
constexpr uint32_t PageCount = 1048576;

struct PhysicalMemoryStats {
    uint32_t total_pages;
    uint32_t free_pages;
    uint32_t reserved_pages;
    uint32_t allocated_pages;
};

class PhysicalMemory {
public:
    // Initialize once from a valid Multiboot memory map.
    static bool init(uint32_t magic, const MultibootInfo* info);
    static bool ready();

    // Return a page-aligned physical address, or zero on failure.
    // Allocation metadata is serialized with local IRQ exclusion.
    // Callers must own their allocation lifetime; no NMI, blocking operation,
    // recursive allocator entry or concurrent boot self-test is supported.
    static uintptr_t allocate(uint32_t pages = 1, uint32_t alignment_pages = 1);

    // Release exactly one previously allocated contiguous run.
    static bool release(uintptr_t address, uint32_t pages = 1);
    static PhysicalMemoryStats stats();
#if defined(__x86_64__)
    // True only when every covered page is excluded from RAM allocation.
    static bool reserved_range(uint64_t address, uint64_t bytes);
#endif
    static bool self_test();
};

} // namespace Memory
} // namespace YuanxiangOS

#endif
