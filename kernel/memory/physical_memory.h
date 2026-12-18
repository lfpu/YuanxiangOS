#ifndef GRAPHOS_PHYSICAL_MEMORY_H
#define GRAPHOS_PHYSICAL_MEMORY_H

#include <stdint.h>
#include "../multiboot.h"

namespace GraphOS {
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
    // Only main-context callers are supported until locking is introduced.
    static uintptr_t allocate(uint32_t pages = 1, uint32_t alignment_pages = 1);

    // Release exactly one previously allocated contiguous run.
    static bool release(uintptr_t address, uint32_t pages = 1);
    static PhysicalMemoryStats stats();
    static bool self_test();
};

} // namespace Memory
} // namespace GraphOS

#endif
