#ifndef YUANXIANGOS_PLATFORM_DMA_TEST_H
#define YUANXIANGOS_PLATFORM_DMA_TEST_H

#include "dma.h"

namespace YuanxiangOS::Platform {

inline bool dma_self_test() {
    const auto before = Memory::PhysicalMemory::stats();
    DmaBuffer buffer;
    bool ok = !buffer.allocate(0) && !buffer.allocate(4096, 3);
    if (!buffer.allocate(4097, 2)) return false;
    ok = ok && buffer.ready() && buffer.pages() == 2 && buffer.size() == 4097;
    ok = ok && !(buffer.cpu_address() & 8191u);
    ok = ok && buffer.device_address() == uint64_t(buffer.cpu_address());
    ok = ok && !buffer.allocate(4096);
    ok = ok && buffer.contains(0, 4097) && buffer.contains(4096, 1);
    ok = ok && !buffer.contains(4096, 2) && !buffer.contains(UINT64_MAX, 1);
    ok = ok && !buffer.contains(0, 0);
    auto* data = reinterpret_cast<volatile uint8_t*>(buffer.cpu_address());
    for (uint32_t i = 0; i < 8192; ++i) if (data[i]) ok = false;
    data[0] = 0x5a;
    data[4096] = 0xa5;
    DmaBuffer::barrier();
    ok = ok && data[0] == 0x5a && data[4096] == 0xa5;
    // No device receives this synthetic test allocation.
    if (!buffer.release_after_quiesce(false)) return false;
    ok = ok && !buffer.ready() && buffer.release_after_quiesce(false);
    const auto after = Memory::PhysicalMemory::stats();
    return ok && before.free_pages == after.free_pages &&
           before.reserved_pages == after.reserved_pages &&
           before.allocated_pages == after.allocated_pages;
}

}
#endif
