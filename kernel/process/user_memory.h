#ifndef YUANXIANGOS_USER_MEMORY_H
#define YUANXIANGOS_USER_MEMORY_H

#include "../memory/virtual_memory.h"

namespace YuanxiangOS {
namespace Process {

class UserMemory {
public:
    static constexpr uint32_t MaxCopyBytes = 65536;

    // Validate the entire span before copying any bytes.
    // The supervisor buffer must be owned by the calling kernel service.
    static bool copy_from_user(const Memory::AddressSpace& space,
                               void* destination, uintptr_t source,
                               uint32_t bytes);

    static bool copy_to_user(const Memory::AddressSpace& space,
                             uintptr_t destination, const void* source,
                             uint32_t bytes);

    static bool self_test();
};

}
}

#endif
