#ifndef GRAPHOS_KERNEL_HEAP_H
#define GRAPHOS_KERNEL_HEAP_H

#include <stdint.h>
#include <stddef.h>

namespace GraphOS {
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
    static bool init(uint32_t pages = 256);
    static bool ready();
    static void* allocate(size_t bytes);
    static bool release(void* pointer);
    static HeapStats stats();
    static bool self_test();
};

} // namespace Memory
} // namespace GraphOS

#endif
