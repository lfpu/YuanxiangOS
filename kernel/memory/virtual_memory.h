#ifndef GRAPHOS_VIRTUAL_MEMORY_H
#define GRAPHOS_VIRTUAL_MEMORY_H

#include <stdint.h>

namespace GraphOS {
namespace Memory {

constexpr uint32_t PagePresent = 1u << 0;
constexpr uint32_t PageWritable = 1u << 1;
constexpr uint32_t PageUser = 1u << 2;
constexpr uint32_t PageWriteThrough = 1u << 3;
constexpr uint32_t PageCacheDisable = 1u << 4;
#if defined(__x86_64__)
constexpr uint64_t PageAddressMask = 0x000FFFFFFFFFF000ULL;
#else
constexpr uint32_t PageAddressMask = 0xFFFFF000u;
#endif

// Private user virtual address window: 1 GiB through 3 GiB.
// The initial implementation supports physical RAM below 1 GiB.
// Supervisor identity mappings outside this window remain shared.
#if defined(__x86_64__)
constexpr uintptr_t UserAddressStart = 0x0000008000000000ULL;
constexpr uintptr_t UserAddressEnd = UserAddressStart + 0x80000000ULL;
#else
constexpr uintptr_t UserAddressStart = 0x40000000u;
constexpr uintptr_t UserAddressEnd = 0xC0000000u;
#endif

struct AddressSpace {
    uintptr_t directory;
};

struct PageMapping {
    uintptr_t physical;
    bool present;
    bool writable;
    bool user;
};

class VirtualMemory {
public:
    static bool initialize();
    static bool ready();
    static bool self_test();

    static uintptr_t kernel_directory();
    static uintptr_t active_directory();

    // A new address space inherits only supervisor kernel mappings.
    static bool create(AddressSpace& space);

    // Destroy an inactive address space and its private page tables.
    // Ownership of mapped data frames remains with the caller.
    static bool destroy(AddressSpace& space);

    // Map one aligned physical frame into the private user window.
    // Reject replacement of any existing mapping.
    static bool map(AddressSpace& space, uintptr_t address,
                    uintptr_t physical, bool writable);

    // Remove one user mapping and return its physical frame.
    // Empty private page tables are reclaimed automatically.
    static bool unmap(AddressSpace& space, uintptr_t address,
                      uintptr_t& physical);

    static PageMapping translate(uintptr_t directory, uintptr_t address);
#if defined(__x86_64__)
    static bool mmio_mapping(uintptr_t address);
#endif

    // Validate every covered page, including overflow and write permission.
    static bool validate_user_range(const AddressSpace& space,
                                    uintptr_t address, uint32_t bytes,
                                    bool write);

    // Only valid kernel or VMM-managed page directories may be activated.
    static bool activate(const AddressSpace& space);
    static void activate_kernel();
};

}
}

#endif
