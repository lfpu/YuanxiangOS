#ifndef YUANXIANGOS_VIRTUAL_MEMORY_H
#define YUANXIANGOS_VIRTUAL_MEMORY_H

#include <stdint.h>

namespace YuanxiangOS {
namespace Memory {

constexpr uint32_t PagePresent = 1u << 0;
constexpr uint32_t PageWritable = 1u << 1;
constexpr uint32_t PageUser = 1u << 2;
constexpr uint32_t PageWriteThrough = 1u << 3;
constexpr uint32_t PageCacheDisable = 1u << 4;
constexpr uint64_t PageAddressMask = 0x000FFFFFFFFFF000ULL;

// Private AMD64 user virtual address window: 512 GiB through 514 GiB.
// Supervisor mappings outside this window remain protected.
constexpr uintptr_t UserAddressStart = 0x0000008000000000ULL;
constexpr uintptr_t UserAddressEnd = UserAddressStart + 0x80000000ULL;
static_assert(sizeof(uintptr_t) == 8, "AMD64 virtual address width");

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
    // Read-only effective execute permission check across all paging levels.
    static bool supervisor_executable(uintptr_t directory, uintptr_t address);
    static bool mmio_mapping(uintptr_t address);

    // Bounded user transfers hold the address-space metadata lock from
    // complete validation through the final byte. The caller owns the
    // supervisor buffer and maintains the AddressSpace object's lifetime.
    // Mapped data frames must not be released before successful unmap or
    // destroy. Remote hardware owners and shared reservations are excluded.
    static constexpr uint32_t MaxUserTransferBytes = 65536;
    static bool copy_from_user(const AddressSpace& space, void* destination,
                               uintptr_t source, uint32_t bytes);
    static bool copy_to_user(const AddressSpace& space, uintptr_t destination,
                             const void* source, uint32_t bytes);
    // Map a validated high physical device resource for the system lifetime.
    // Main kernel context only; never use this interface for ordinary RAM.
    static uintptr_t map_device_mmio(uint64_t physical, uint64_t bytes);

    // Validate every covered page, including overflow and write permission.
    static bool validate_user_range(const AddressSpace& space,
                                    uintptr_t address, uint32_t bytes,
                                    bool write);

    // Only valid kernel or VMM-managed page directories may be activated.
    static bool activate(const AddressSpace& space);
    static void activate_kernel();

#if defined(__x86_64__) && defined(YUANXIANGOS_SMP_FIXTURE)
    // Acceptance-only bridge for the independently verified shared TLB
    // protocol. Reserve before any raw CR3 activation. Release requires
    // proof of complete invalidation, departure and external retirement.
    // No release is permitted on timeout or uncertain CPU state.
    static bool fixture_reserve_shared(const AddressSpace& space);
    static bool fixture_release_shared(const AddressSpace& space);
#endif
};

}
}

#endif
