#include "user_memory.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS {
namespace Process {

using Memory::VirtualMemory;
using Memory::PhysicalMemory;
using Memory::AddressSpace;
using Memory::PageSize;

bool UserMemory::copy_from_user(const AddressSpace& space, void* destination,
                                uintptr_t source, uint32_t bytes) {
    static_assert(MaxCopyBytes == VirtualMemory::MaxUserTransferBytes);
    return VirtualMemory::copy_from_user(space, destination, source, bytes);
}

bool UserMemory::copy_to_user(const AddressSpace& space, uintptr_t destination,
                              const void* source, uint32_t bytes) {
    static_assert(MaxCopyBytes == VirtualMemory::MaxUserTransferBytes);
    return VirtualMemory::copy_to_user(space, destination, source, bytes);
}

bool UserMemory::self_test() {
    const auto before = PhysicalMemory::stats();
    AddressSpace space = {};
    const uintptr_t a = PhysicalMemory::allocate();
    const uintptr_t b = PhysicalMemory::allocate();
    const uintptr_t c = PhysicalMemory::allocate();
    constexpr uintptr_t base = Memory::UserAddressStart;
    bool ok = a && b && c && VirtualMemory::create(space);
    if (ok) ok = VirtualMemory::map(space, base, a, true) &&
                 VirtualMemory::map(space, base + PageSize, b, true) &&
                 VirtualMemory::map(space, base + 2 * PageSize, c, false);
    if (ok) {
        const uint8_t input[] = {1, 2, 3, 4, 5, 6, 7, 8};
        uint8_t output[8] = {};
        constexpr uintptr_t cross = base + PageSize - 4;
        ok = copy_to_user(space, cross, input, sizeof(input)) &&
             copy_from_user(space, output, cross, sizeof(output));
        for (uint32_t i = 0; i < sizeof(input); ++i)
            if (input[i] != output[i]) ok = false;
        if (copy_to_user(space, base + 2 * PageSize, input, sizeof(input))) ok = false;
        if (copy_from_user(space, output, 0x100000u, sizeof(output))) ok = false;
        if (copy_from_user(space, output, 0, sizeof(output))) ok = false;
        if (copy_from_user(space, output, 0xFFFFFFFCu, sizeof(output))) ok = false;
        if (copy_from_user(space, output, base + 3 * PageSize, sizeof(output))) ok = false;
        if (copy_from_user(space, output, base, 0)) ok = false;
        if (copy_from_user(space, output, base, MaxCopyBytes + 1)) ok = false;
        // Crossing from writable into read-only must not partially modify data.
        auto* tail = reinterpret_cast<volatile uint8_t*>(b + PageSize - 4);
        for (uint32_t i = 0; i < 4; ++i) tail[i] = 0x5A;
        if (copy_to_user(space, base + 2 * PageSize - 4, input, sizeof(input))) ok = false;
        for (uint32_t i = 0; i < 4; ++i) if (tail[i] != 0x5A) ok = false;
    }
    // Never release backing frames if address-space retirement failed.
    if (space.directory && !VirtualMemory::destroy(space)) return false;
    if (a && !PhysicalMemory::release(a)) ok = false;
    if (b && !PhysicalMemory::release(b)) ok = false;
    if (c && !PhysicalMemory::release(c)) ok = false;
    const auto after = PhysicalMemory::stats();
    return ok && before.free_pages == after.free_pages &&
           before.allocated_pages == after.allocated_pages &&
           before.reserved_pages == after.reserved_pages;
}

}
}
