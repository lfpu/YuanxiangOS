#ifndef YUANXIANGOS_KERNEL_HEAP_H
#define YUANXIANGOS_KERNEL_HEAP_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS {
namespace Memory {

struct HeapStats {
    size_t capacity;
    size_t free_bytes;
    size_t allocated_bytes;
    uint32_t allocated_blocks;
    uint32_t free_blocks;
};

class KernelHeap {
public:
    static constexpr size_t Alignment = 16;
    // BSP boot-only initialization, before concurrent allocation callers.
    static bool init(uint32_t pages = 256);
    static bool ready();
    // Metadata operations are serialized with local IRQ exclusion.
    // Payload lifetime and synchronization remain caller responsibilities.
    // No NMI, recursive entry or blocking operation is supported.
    static void* allocate(size_t bytes);
    static bool release(void* pointer);
    static HeapStats stats();
    // Boot-only composite test, with other allocation callers quiescent.
    static bool self_test();
};

} // namespace Memory
} // namespace YuanxiangOS

#endif
