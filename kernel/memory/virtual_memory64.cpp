#include "virtual_memory.h"
#include "paging64.h"
#include "physical_memory.h"
#include "../boot/boot_info.h"

extern "C" uint8_t __text_start[], __text_end[];
extern "C" uint8_t __rodata_start[], __rodata_end[];

namespace GraphOS {
namespace Memory {
namespace {
using namespace Paging64;
constexpr uint32_t MaxSpaces = 64;
uintptr_t root = 0;
uintptr_t spaces[MaxSpaces]{};
bool initialized = false;

static_assert(UserAddressStart == UserStart && UserAddressEnd == UserEnd, "VMM user window mismatch");

uint64_t* table(uintptr_t address) {
    return reinterpret_cast<uint64_t*>(address & AddressMask);
}

uintptr_t allocate_table() {
    const uintptr_t address = PhysicalMemory::allocate();
    if (!address) return 0;
    auto* entries = reinterpret_cast<volatile uint64_t*>(address);
    for (uint32_t i = 0; i < Entries; ++i) entries[i] = 0;
    return address;
}

bool known_space(uintptr_t address) {
    if (!address) return false;
    for (uint32_t i = 0; i < MaxSpaces; ++i) {
        if (spaces[i] == address) return true;
    }
    return false;
}

void load_root(uintptr_t address) {
    asm volatile("mov %0, %%cr3" :: "r"(address) : "memory");
}

void invalidate(uintptr_t address) {
    asm volatile("invlpg (%0)" :: "r"(address) : "memory");
}

bool empty_table(uintptr_t address) {
    const auto* entries = table(address);
    for (uint32_t i = 0; i < Entries; ++i) {
        if (entries[i] & Present) return false;
    }
    return true;
}

// Release page-table frames, not the data frames referenced by their leaves.
bool release_tree(uintptr_t address, uint32_t level) {
    if (!address || !level || level > 4) return false;
    auto* entries = table(address);
    if (level > 1) {
        for (uint32_t i = 0; i < Entries; ++i) {
            if (!(entries[i] & Present) || (entries[i] & LargePage)) continue;
            if (!release_tree(entries[i] & AddressMask, level - 1)) return false;
            entries[i] = 0;
        }
    }
    return PhysicalMemory::release(address);
}

void discard_root() {
    if (root) release_tree(root, 4);
    root = 0;
}

// Resolve a 4 KiB leaf and roll back newly allocated tables on failure.
uint64_t* leaf(uintptr_t directory, uintptr_t address, bool user, bool create) {
    if (!directory || !canonical(address)) return nullptr;
    constexpr uint32_t shifts[] = {ShiftL4, ShiftL3, ShiftL2};
    uint64_t* created_entries[3]{};
    uintptr_t created_frames[3]{};
    uint32_t created_count = 0;
    uintptr_t current = directory;
    for (uint32_t depth = 0; depth < 3; ++depth) {
        auto& entry = table(current)[index(address, shifts[depth])];
        if (!(entry & Present)) {
            if (!create) goto failed;
            const uintptr_t child = allocate_table();
            if (!child) goto failed;
            entry = child | Present | Writable | (user ? User : 0ULL);
            created_entries[created_count] = &entry;
            created_frames[created_count++] = child;
        } else if ((entry & LargePage) || (user && !(entry & User)) || (!user && (entry & User))) {
            goto failed;
        }
        current = entry & AddressMask;
    }
    return &table(current)[index(address, ShiftL1)];
failed:
    while (created_count) {
        --created_count;
        *created_entries[created_count] = 0;
        PhysicalMemory::release(created_frames[created_count]);
    }
    return nullptr;
}

bool identity_page(uintptr_t address, uint64_t flags) {
    if (!address || address >= PhysicalLimit || !aligned(address)) return false;
    auto* entry = leaf(root, address, false, true);
    if (!entry) return false;
    *entry = address | flags | Present;
    return true;
}

bool readonly_range(uintptr_t start, uintptr_t end) {
    if (!aligned(start) || !aligned(end) || end < start || end > PhysicalLimit) return false;
    for (uintptr_t p = start; p < end; p += PageSize) {
        if (!identity_page(p, 0)) return false;
    }
    return true;
}

bool map_uncached_range(uint64_t start, uint64_t bytes) {
    if (!start || !bytes || start >= PhysicalLimit || bytes > PhysicalLimit - start) return false;
    const uintptr_t first = start & AddressMask;
    const uintptr_t end = (start + bytes + PageSize - 1ULL) & AddressMask;
    for (uintptr_t p = first; p < end; p += PageSize) {
        if (!identity_page(p, Writable | CacheDisable | WriteThrough)) return false;
    }
    return true;
}

} // namespace

bool VirtualMemory::initialize() {
    if (initialized) return true;
    if (!PhysicalMemory::ready()) return false;
    const auto* info = Boot::info();
    if (!info || !(info->flags & MultibootMemoryMapFlag)) return false;
    root = allocate_table();
    if (!root) return false;

    // Keep low physical RAM and MMIO accessible to the supervisor.
    // User mappings occupy an independent PML4 slot.
    const auto stats = PhysicalMemory::stats();
    const uint64_t ram_end = static_cast<uint64_t>(stats.total_pages) * PageSize;
    if (!ram_end || ram_end > PhysicalLimit) {
        discard_root();
        return false;
    }
    // Default to uncached mappings. Enable normal caching only for RAM
    // explicitly described as available by the firmware memory map.
    for (uintptr_t p = PageSize; p < PhysicalLimit; p += PageSize) {
        if (!identity_page(p, Writable | CacheDisable | WriteThrough)) {
            discard_root();
            return false;
        }
    }
    for (uint32_t pass = 0; pass < 2; ++pass) {
        uint32_t offset = 0;
        while (offset < info->mmap_length) {
            const auto* range = reinterpret_cast<const MultibootMemoryMapEntry*>(static_cast<uintptr_t>(info->mmap_addr) + offset);
            if (range->size < 20 || range->size > info->mmap_length - offset - 4) {
                discard_root();
                return false;
            }
            const bool available = range->type == 1;
            if (available == (pass == 0) && range->length && range->address < PhysicalLimit) {
                const uint64_t length = range->length > PhysicalLimit - range->address ? PhysicalLimit - range->address : range->length;
                const uint64_t end_address = range->address + length;
                uint64_t first = available ? (range->address + PageSize - 1ULL) & AddressMask : range->address & AddressMask;
                const uint64_t end = available ? end_address & AddressMask : (end_address + PageSize - 1ULL) & AddressMask;
                if (!first) first = PageSize;
                for (uintptr_t p = first; p < end; p += PageSize) {
                    const uint64_t flags = available ? Writable : Writable | CacheDisable | WriteThrough;
                    if (!identity_page(p, flags)) {
                        discard_root();
                        return false;
                    }
                }
            }
            offset += range->size + 4;
        }
    }
    if (info->flags & MultibootFramebufferFlag) {
        if (!map_uncached_range(info->framebuffer_addr, static_cast<uint64_t>(info->framebuffer_pitch) * info->framebuffer_height)) {
            discard_root();
            return false;
        }
    }
    if (!readonly_range(reinterpret_cast<uintptr_t>(__text_start), reinterpret_cast<uintptr_t>(__text_end)) ||
        !readonly_range(reinterpret_cast<uintptr_t>(__rodata_start), reinterpret_cast<uintptr_t>(__rodata_end))) {
        discard_root();
        return false;
    }
    load_root(root);
    uint64_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 1ULL << 16;
    asm volatile("mov %0, %%cr0" :: "r"(cr0) : "memory");
    initialized = true;
    return true;
}

bool VirtualMemory::ready() { return initialized; }
uintptr_t VirtualMemory::kernel_directory() { return root; }

uintptr_t VirtualMemory::active_directory() {
    uintptr_t value;
    asm volatile("mov %%cr3, %0" : "=r"(value));
    return value & AddressMask;
}

bool VirtualMemory::create(AddressSpace& space) {
    if (!initialized || space.directory) return false;
    uint32_t slot = 0;
    while (slot < MaxSpaces && spaces[slot]) ++slot;
    if (slot == MaxSpaces) return false;
    const uintptr_t directory = allocate_table();
    if (!directory) return false;
    // Share supervisor mappings, never private user page tables.
    table(directory)[0] = table(root)[0];
    spaces[slot] = directory;
    space.directory = directory;
    return true;
}

bool VirtualMemory::destroy(AddressSpace& space) {
    if (!known_space(space.directory) || active_directory() == space.directory) return false;
    auto& user_slot = table(space.directory)[UserSlot];
    if (user_slot & Present) {
        if (!release_tree(user_slot & AddressMask, 3)) return false;
        user_slot = 0;
    }
    if (!PhysicalMemory::release(space.directory)) return false;
    for (uint32_t i = 0; i < MaxSpaces; ++i) {
        if (spaces[i] == space.directory) {
            spaces[i] = 0;
            break;
        }
    }
    space.directory = 0;
    return true;
}

bool VirtualMemory::map(AddressSpace& space, uintptr_t address, uintptr_t physical, bool writable) {
    if (!known_space(space.directory) || !user_address(address) || !aligned(address) ||
        !physical || !aligned(physical) || physical >= PhysicalLimit) return false;
    auto* entry = leaf(space.directory, address, true, true);
    if (!entry || (*entry & Present)) return false;
    *entry = physical | Present | User | (writable ? Writable : 0ULL);
    if (active_directory() == space.directory) invalidate(address);
    return true;
}

bool VirtualMemory::unmap(AddressSpace& space, uintptr_t address, uintptr_t& physical) {
    physical = 0;
    if (!known_space(space.directory) || !user_address(address) || !aligned(address)) return false;
    constexpr uint32_t shifts[] = {ShiftL4, ShiftL3, ShiftL2};
    uintptr_t children[3]{};
    uint64_t* parents[3]{};
    uintptr_t current = space.directory;
    for (uint32_t depth = 0; depth < 3; ++depth) {
        auto& entry = table(current)[index(address, shifts[depth])];
        if (!(entry & Present) || !(entry & User) || (entry & LargePage)) return false;
        parents[depth] = &entry;
        children[depth] = entry & AddressMask;
        current = children[depth];
    }
    auto& entry = table(current)[index(address, ShiftL1)];
    if (!(entry & Present)) return false;
    physical = entry & AddressMask;
    entry = 0;
    const bool active = active_directory() == space.directory;
    if (active) invalidate(address);
    // Reclaim empty private tables from PT through PDPT.
    for (int depth = 2; depth >= 0; --depth) {
        if (!empty_table(children[depth])) break;
        *parents[depth] = 0;
        if (active) load_root(space.directory);
        if (!PhysicalMemory::release(children[depth])) return false;
    }
    return true;
}

PageMapping VirtualMemory::translate(uintptr_t directory, uintptr_t address) {
    PageMapping result{};
    if (!initialized || !canonical(address) || !directory ||
        (directory != root && !known_space(directory))) return result;
    constexpr uint32_t shifts[] = {ShiftL4, ShiftL3, ShiftL2, ShiftL1};
    bool user = true;
    bool writable = true;
    uintptr_t current = directory;
    for (uint32_t depth = 0; depth < 4; ++depth) {
        const uint64_t entry = table(current)[index(address, shifts[depth])];
        if (!(entry & Present)) return result;
        user = user && ((entry & User) != 0);
        writable = writable && ((entry & Writable) != 0);
        if (depth == 3) {
            result.physical = (entry & AddressMask) | (address & (PageSize - 1u));
            result.present = true;
            result.writable = writable;
            result.user = user;
            return result;
        }
        if (entry & LargePage) return result;
        current = entry & AddressMask;
    }
    return result;
}

bool VirtualMemory::mmio_mapping(uintptr_t address) {
    if (!initialized || !root || !address || address >= PhysicalLimit) return false;
    const auto mapping = translate(root, address);
    if (!mapping.present || mapping.user || !mapping.writable || mapping.physical != address) return false;
    const auto* entry = leaf(root, address, false, false);
    if (!entry) return false;
    constexpr uint64_t Required = Present | Writable | CacheDisable | WriteThrough;
    return (*entry & Required) == Required && !(*entry & User) && !(*entry & (1ULL << 7));
}

bool VirtualMemory::validate_user_range(const AddressSpace& space, uintptr_t address, uint32_t bytes, bool write) {
    if (!known_space(space.directory) || !bytes || !user_address(address) ||
        bytes > UserEnd - address) return false;
    const uintptr_t first = address & AddressMask;
    const uintptr_t last = (address + bytes - 1ULL) & AddressMask;
    for (uintptr_t page = first;; page += PageSize) {
        const auto mapping = translate(space.directory, page);
        if (!mapping.present || !mapping.user || (write && !mapping.writable)) return false;
        if (page == last) return true;
    }
}

bool VirtualMemory::activate(const AddressSpace& space) {
    if (!initialized || !known_space(space.directory)) return false;
    load_root(space.directory);
    return true;
}

void VirtualMemory::activate_kernel() {
    if (initialized) load_root(root);
}

bool VirtualMemory::self_test() {
    if (!initialized || active_directory() != root) return false;
    uint64_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    if ((cr0 & 0x80010000ULL) != 0x80010000ULL) return false;
    if (translate(root, 0).present || translate(root, UserStart).present) return false;
    if (translate(root, 0x0000800000000000ULL).present) return false;
    const auto text = translate(root, reinterpret_cast<uintptr_t>(__text_start));
    const auto ro = translate(root, reinterpret_cast<uintptr_t>(__rodata_start));
    if (!text.present || text.user || text.writable || !ro.present || ro.user || ro.writable) return false;

    const auto before = PhysicalMemory::stats();
    AddressSpace a{}, b{};
    const uintptr_t pa = PhysicalMemory::allocate();
    const uintptr_t pb = PhysicalMemory::allocate();
    bool ok = pa && pb && create(a) && create(b);
    if (ok) {
        *reinterpret_cast<volatile uint64_t*>(pa) = 0x123456789ABCDEF0ULL;
        *reinterpret_cast<volatile uint64_t*>(pb) = 0xFEDCBA9876543210ULL;
        ok = map(a, UserStart, pa, true) && map(b, UserStart, pb, false);
    }
    if (ok) {
        const auto ma = translate(a.directory, UserStart + 8);
        const auto mb = translate(b.directory, UserStart + 8);
        if (!ma.present || !ma.user || !ma.writable || ma.physical != pa + 8) ok = false;
        if (!mb.present || !mb.user || mb.writable || mb.physical != pb + 8) ok = false;
        if (map(a, UserStart, pb, true) || map(a, 0x100000u, pa, true) || map(a, UserStart + 1, pa, true)) ok = false;
        if (map(a, UserStart + PageSize, PhysicalLimit, true)) ok = false;
        if (!validate_user_range(a, UserStart, PageSize, true)) ok = false;
        if (!validate_user_range(b, UserStart, PageSize, false)) ok = false;
        if (validate_user_range(b, UserStart, 4, true)) ok = false;
        if (validate_user_range(a, UserStart + PageSize - 2, 4, false)) ok = false;
        if (validate_user_range(a, UserEnd - 1, 2, false)) ok = false;
        if (validate_user_range(a, 0x100000u, 4, false)) ok = false;
        if (validate_user_range(a, UserStart, 0xFFFFFFFFu, false)) ok = false;

        if (activate(a)) {
            if (active_directory() != a.directory || destroy(a)) ok = false;
            auto* p = reinterpret_cast<volatile uint64_t*>(UserStart);
            if (*p != 0x123456789ABCDEF0ULL) ok = false;
            *p = 0x1122334455667788ULL;
        } else ok = false;
        if (activate(b)) {
            if (*reinterpret_cast<volatile uint64_t*>(UserStart) != 0xFEDCBA9876543210ULL) ok = false;
        } else ok = false;
        activate_kernel();
        if (*reinterpret_cast<volatile uint64_t*>(pa) != 0x1122334455667788ULL) ok = false;
        if (translate(root, UserStart).present) ok = false;

        // Exercise a second PDPT index inside the private user PML4 slot.
        const uintptr_t far = UserStart + 0x40000000ULL;
        if (!map(a, far, pa, false)) ok = false;
        else {
            uintptr_t released = 0;
            if (!unmap(a, far, released) || released != pa || translate(a.directory, far).present) ok = false;
        }
    }
    activate_kernel();
    if (a.directory) {
        if (translate(a.directory, UserStart).present) {
            uintptr_t released = 0;
            if (!unmap(a, UserStart, released) || released != pa || translate(a.directory, UserStart).present) ok = false;
        }
        if (!destroy(a)) ok = false;
    }
    if (b.directory && !destroy(b)) ok = false;
    if (pa && !PhysicalMemory::release(pa)) ok = false;
    if (pb && !PhysicalMemory::release(pb)) ok = false;
    const auto after = PhysicalMemory::stats();
    return ok && before.free_pages == after.free_pages &&
           before.allocated_pages == after.allocated_pages &&
           before.reserved_pages == after.reserved_pages &&
           active_directory() == root;
}

} // namespace Memory
} // namespace GraphOS
