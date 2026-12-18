#include "virtual_memory.h"
#include "physical_memory.h"
#include "../multiboot.h"

extern "C" uint8_t __text_start[], __text_end[];
extern "C" uint8_t __rodata_start[], __rodata_end[];

namespace GraphOS {
namespace Memory {
namespace {

constexpr uint32_t Entries = 1024;
constexpr uint32_t UserFirst = UserAddressStart >> 22;
constexpr uint32_t UserLast = UserAddressEnd >> 22;
constexpr uint32_t MaxSpaces = 64;
uintptr_t root = 0;
uintptr_t spaces[MaxSpaces] = {};
bool initialized = false;

uint32_t* table(uintptr_t address) {
    return reinterpret_cast<uint32_t*>(address & PageAddressMask);
}

uintptr_t allocate_table() {
    const uintptr_t address = PhysicalMemory::allocate();
    if (!address) return 0;
    auto* entries = reinterpret_cast<volatile uint32_t*>(address);
    for (uint32_t i = 0; i < Entries; ++i) entries[i] = 0;
    return address;
}

bool aligned(uintptr_t address) {
    return (address & (PageSize - 1u)) == 0;
}

bool user_address(uintptr_t address) {
    return address >= UserAddressStart && address < UserAddressEnd;
}

bool known_space(uintptr_t directory) {
    if (!directory) return false;
    for (uint32_t i = 0; i < MaxSpaces; ++i)
        if (spaces[i] == directory) return true;
    return false;
}

void load_directory(uintptr_t directory) {
    asm volatile("mov %0, %%cr3" : : "r"(directory) : "memory");
}

void invalidate(uintptr_t address) {
    asm volatile("invlpg (%0)" : : "r"(address) : "memory");
}

bool identity_page(uintptr_t address, uint32_t flags) {
    if (!address || user_address(address)) return false;
    uint32_t* pd = table(root);
    const uint32_t di = address >> 22;
    if (!(pd[di] & PagePresent)) {
        const uintptr_t pt = allocate_table();
        if (!pt) return false;
        pd[di] = pt | PagePresent | PageWritable;
    }
    table(pd[di])[(address >> 12) & 1023u] = address | flags | PagePresent;
    return true;
}

void discard_root() {
    if (!root) return;
    auto* pd = table(root);
    for (uint32_t i = 0; i < Entries; ++i)
        if (pd[i] & PagePresent) PhysicalMemory::release(pd[i] & PageAddressMask);
    PhysicalMemory::release(root);
    root = 0;
}

bool readonly_range(uintptr_t start, uintptr_t end) {
    if (!aligned(start) || !aligned(end) || end < start) return false;
    for (uintptr_t p = start; p < end; p += PageSize)
        if (!identity_page(p, 0)) return false;
    return true;
}

}

bool VirtualMemory::initialize() {
    if (initialized) return true;
    if (!PhysicalMemory::ready()) return false;
    const auto stats = PhysicalMemory::stats();
    if (stats.total_pages > UserAddressStart / PageSize) return false;
    const auto* info = reinterpret_cast<const MultibootInfo*>(multiboot_info_ptr);
    if (!info || !(info->flags & MultibootFramebufferFlag)) return false;
    const uint64_t fb_start = info->framebuffer_addr;
    const uint64_t fb_bytes = static_cast<uint64_t>(info->framebuffer_pitch) * info->framebuffer_height;
    if (!fb_start || !fb_bytes || fb_start >= 0x100000000ULL ||
        fb_bytes > 0x100000000ULL - fb_start) return false;
    const uint64_t fb_end = fb_start + fb_bytes;
    if (fb_start < UserAddressEnd && fb_end > UserAddressStart) return false;

    root = allocate_table();
    if (!root) return false;
    for (uint32_t page = 1; page < UserFirst * Entries; ++page) {
        if (!identity_page(page << 12, PageWritable)) {
            discard_root(); return false;
        }
    }
    for (uint32_t page = UserLast * Entries; page < 1048576u; ++page) {
        if (!identity_page(page << 12, PageWritable | PageCacheDisable | PageWriteThrough)) {
            discard_root(); return false;
        }
    }
    const uint32_t fb_first = static_cast<uint32_t>(fb_start >> 12);
    const uint32_t fb_last = static_cast<uint32_t>((fb_end + 4095u) >> 12);
    for (uint32_t page = fb_first; page < fb_last; ++page) {
        if (!identity_page(page << 12, PageWritable | PageCacheDisable | PageWriteThrough)) {
            discard_root(); return false;
        }
    }
    if (!readonly_range(reinterpret_cast<uintptr_t>(__text_start), reinterpret_cast<uintptr_t>(__text_end)) ||
        !readonly_range(reinterpret_cast<uintptr_t>(__rodata_start), reinterpret_cast<uintptr_t>(__rodata_end))) {
        discard_root(); return false;
    }
    load_directory(root);
    uint32_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= (1u << 31) | (1u << 16);
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
    initialized = true;
    return true;
}

bool VirtualMemory::ready() { return initialized; }
uintptr_t VirtualMemory::kernel_directory() { return root; }
uintptr_t VirtualMemory::active_directory() {
    uintptr_t address;
    asm volatile("mov %%cr3, %0" : "=r"(address));
    return address & PageAddressMask;
}

bool VirtualMemory::create(AddressSpace& space) {
    if (!initialized || space.directory) return false;
    uint32_t slot = 0;
    while (slot < MaxSpaces && spaces[slot]) ++slot;
    if (slot == MaxSpaces) return false;
    const uintptr_t directory = allocate_table();
    if (!directory) return false;
    auto* target = table(directory);
    const auto* source = table(root);
    for (uint32_t i = 0; i < Entries; ++i) {
        if (i < UserFirst || i >= UserLast) target[i] = source[i];
    }
    spaces[slot] = directory;
    space.directory = directory;
    return true;
}

bool VirtualMemory::destroy(AddressSpace& space) {
    if (!known_space(space.directory) || active_directory() == space.directory) return false;
    auto* pd = table(space.directory);
    for (uint32_t i = UserFirst; i < UserLast; ++i) {
        if (pd[i] & PagePresent) {
            if (!PhysicalMemory::release(pd[i] & PageAddressMask)) return false;
            pd[i] = 0;
        }
    }
    if (!PhysicalMemory::release(space.directory)) return false;
    for (uint32_t i = 0; i < MaxSpaces; ++i) {
        if (spaces[i] == space.directory) { spaces[i] = 0; break; }
    }
    space.directory = 0;
    return true;
}

bool VirtualMemory::map(AddressSpace& space, uintptr_t address,
                        uintptr_t physical, bool writable) {
    if (!known_space(space.directory) || !user_address(address) ||
        !aligned(address) || !physical || !aligned(physical) ||
        physical >= UserAddressStart) return false;
    auto* pd = table(space.directory);
    const uint32_t di = address >> 22;
    if (!(pd[di] & PagePresent)) {
        const uintptr_t pt = allocate_table();
        if (!pt) return false;
        pd[di] = pt | PagePresent | PageWritable | PageUser;
    }
    auto& entry = table(pd[di])[(address >> 12) & 1023u];
    if (entry & PagePresent) return false;
    entry = physical | PagePresent | PageUser | (writable ? PageWritable : 0u);
    if (active_directory() == space.directory) invalidate(address);
    return true;
}

bool VirtualMemory::unmap(AddressSpace& space, uintptr_t address,
                          uintptr_t& physical) {
    physical = 0;
    if (!known_space(space.directory) || !user_address(address) || !aligned(address)) return false;
    auto* pd = table(space.directory);
    const uint32_t di = address >> 22;
    if (!(pd[di] & PagePresent)) return false;
    auto* pt = table(pd[di]);
    auto& entry = pt[(address >> 12) & 1023u];
    if (!(entry & PagePresent)) return false;
    physical = entry & PageAddressMask;
    entry = 0;
    const bool active = active_directory() == space.directory;
    if (active) invalidate(address);
    for (uint32_t i = 0; i < Entries; ++i)
        if (pt[i] & PagePresent) return true;
    const uintptr_t empty_table = pd[di] & PageAddressMask;
    pd[di] = 0;
    if (active) load_directory(space.directory);
    return PhysicalMemory::release(empty_table);
}

PageMapping VirtualMemory::translate(uintptr_t directory, uintptr_t address) {
    PageMapping result = {};
    if (!initialized || !directory || (directory != root && !known_space(directory))) return result;
    const uint32_t pde = table(directory)[address >> 22];
    if (!(pde & PagePresent)) return result;
    const uint32_t pte = table(pde)[(address >> 12) & 1023u];
    if (!(pte & PagePresent)) return result;
    result.physical = (pte & PageAddressMask) | (address & 4095u);
    result.present = true;
    result.user = (pde & pte & PageUser) != 0;
    result.writable = (pde & pte & PageWritable) != 0;
    return result;
}

bool VirtualMemory::validate_user_range(const AddressSpace& space,
                                        uintptr_t address, uint32_t bytes,
                                        bool write) {
    if (!known_space(space.directory) || !bytes || !user_address(address)) return false;
    if (bytes > UserAddressEnd - address) return false;
    const uintptr_t last = (address + bytes - 1u) & PageAddressMask;
    for (uintptr_t page = address & PageAddressMask;; page += PageSize) {
        const auto mapping = translate(space.directory, page);
        if (!mapping.present || !mapping.user || (write && !mapping.writable)) return false;
        if (page == last) return true;
    }
}

bool VirtualMemory::activate(const AddressSpace& space) {
    if (!initialized || !known_space(space.directory)) return false;
    load_directory(space.directory);
    return true;
}

void VirtualMemory::activate_kernel() {
    if (initialized) load_directory(root);
}

bool VirtualMemory::self_test() {
    if (!initialized || active_directory() != root) return false;
    uint32_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    if ((cr0 & 0x80010000u) != 0x80010000u) return false;
    if (translate(root, 0).present || translate(root, UserAddressStart).present) return false;
    const auto text = translate(root, reinterpret_cast<uintptr_t>(__text_start));
    const auto ro = translate(root, reinterpret_cast<uintptr_t>(__rodata_start));
    if (!text.present || text.user || text.writable || !ro.present || ro.user || ro.writable) return false;

    const auto before = PhysicalMemory::stats();
    AddressSpace a = {}, b = {};
    const uintptr_t pa = PhysicalMemory::allocate();
    const uintptr_t pb = PhysicalMemory::allocate();
    const uintptr_t va = UserAddressStart;
    bool ok = pa && pb && create(a) && create(b);
    if (ok) {
        *reinterpret_cast<volatile uint32_t*>(pa) = 0x12345678u;
        *reinterpret_cast<volatile uint32_t*>(pb) = 0x87654321u;
        ok = map(a, va, pa, true) && map(b, va, pb, false);
    }
    if (ok) {
        if (map(a, va, pb, true) || map(a, 0x100000u, pa, true) || map(a, va + 1u, pa, true)) ok = false;
        const auto ma = translate(a.directory, va + 8u);
        const auto mb = translate(b.directory, va + 8u);
        if (!ma.present || !ma.user || !ma.writable || ma.physical != pa + 8u) ok = false;
        if (!mb.present || !mb.user || mb.writable || mb.physical != pb + 8u) ok = false;
        if (!validate_user_range(a, va, PageSize, true)) ok = false;
        if (!validate_user_range(b, va, PageSize, false)) ok = false;
        if (validate_user_range(b, va, 4, true)) ok = false;
        if (validate_user_range(a, va + PageSize - 2, 4, false)) ok = false;
        if (validate_user_range(a, 0x100000u, 4, false)) ok = false;
        if (validate_user_range(a, UserAddressEnd - 1, 2, false)) ok = false;
        if (validate_user_range(a, va, 0xFFFFFFFFu, false)) ok = false;
        if (activate(a)) {
            if (active_directory() != a.directory || destroy(a)) ok = false;
            auto* shared_va = reinterpret_cast<volatile uint32_t*>(va);
            if (*shared_va != 0x12345678u) ok = false;
            *shared_va = 0xCAFEBABEu;
        } else ok = false;
        if (activate(b)) {
            if (*reinterpret_cast<volatile uint32_t*>(va) != 0x87654321u) ok = false;
        } else ok = false;
        activate_kernel();
        if (*reinterpret_cast<volatile uint32_t*>(pa) != 0xCAFEBABEu) ok = false;
        if (translate(root, va).present) ok = false;
    }
    activate_kernel();
    if (a.directory) {
        if (translate(a.directory, va).present) {
            uintptr_t released = 0;
            if (!unmap(a, va, released) || released != pa || translate(a.directory, va).present) ok = false;
        }
        if (!destroy(a)) ok = false;
    }
    if (b.directory && !destroy(b)) ok = false;
    if (pa && !PhysicalMemory::release(pa)) ok = false;
    if (pb && !PhysicalMemory::release(pb)) ok = false;
    const auto after = PhysicalMemory::stats();
    return ok && before.free_pages == after.free_pages &&
           before.allocated_pages == after.allocated_pages &&
           before.reserved_pages == after.reserved_pages;
}

}
}
