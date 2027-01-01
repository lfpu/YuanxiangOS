#ifndef YUANXIANGOS_PLATFORM_MMIO_RANGE_H
#define YUANXIANGOS_PLATFORM_MMIO_RANGE_H

#include <stdint.h>
#include "../memory/virtual_memory.h"

namespace YuanxiangOS {
namespace Platform {

// The current native bootstrap and permanent kernel mapping support
// identity-mapped device resources below 4 GiB. This is independent
// of the much higher AMD64 user virtual address window.
inline bool supported_mmio_range(uint64_t start, uint64_t bytes) {
    constexpr uint64_t limit = 0x100000000ULL;
#if defined(__x86_64__)
    constexpr uint64_t minimum = 0xC0000000ULL;
#else
    constexpr uint64_t minimum = Memory::UserAddressEnd;
#endif
    return bytes && start >= minimum && start < limit && bytes <= limit - start;
}

}
}

#endif
