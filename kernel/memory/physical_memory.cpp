#include "physical_memory.h"
#include "../sync/irq_spinlock.h"

extern "C" uint8_t __kernel_start[];
extern "C" uint8_t __kernel_end[];

namespace YuanxiangOS {
namespace Memory {
namespace {

constexpr uint64_t AddressLimit = 0x100000000ULL;
constexpr uint32_t Reserved = 0;
constexpr uint32_t Available = 1;
constexpr uint32_t RunStart = 2;
constexpr uint32_t RunBody = 3;

// Two bits per page: reserved, available, allocation head or continuation.
uint8_t page_map[PageCount / 4];
bool initialized = false;
uint32_t managed_pages = 0;
uint32_t search_hint = 256;

// Protect the complete allocator transaction, including packed page-map
// updates, contiguous-run validation, search hint and statistics.
// No callback, IPI wait or scheduling operation is permitted under this lock.
Sync::SpinLock physical_lock;

uint32_t state(uint32_t page) {
    return (page_map[page >> 2] >> ((page & 3u) * 2u)) & 3u;
}

void set_state(uint32_t page, uint32_t value) {
    const uint32_t shift = (page & 3u) * 2u;
    uint8_t& cell = page_map[page >> 2];
    cell = static_cast<uint8_t>((cell & ~(3u << shift)) | (value << shift));
}

uint64_t range_end(uint64_t start, uint64_t length) {
    if (start >= AddressLimit) return AddressLimit;
    return length > AddressLimit - start ? AddressLimit : start + length;
}

void mark_range(uint64_t start, uint64_t length, bool available) {
    if (!length || start >= AddressLimit) return;
    const uint64_t end = range_end(start, length);
    const uint32_t first = static_cast<uint32_t>((start + (available ? PageSize - 1u : 0u)) >> 12);
    const uint32_t last = static_cast<uint32_t>((end + (available ? 0u : PageSize - 1u)) >> 12);
    for (uint32_t page = first; page < last && page < PageCount; ++page) {
        set_state(page, available ? Available : Reserved);
    }
    if (available && last > managed_pages) managed_pages = last;
}

void reserve(uint64_t address, uint64_t bytes) {
    mark_range(address, bytes, false);
}

bool valid_span(uint32_t address, uint64_t bytes) {
    return address != 0 && bytes <= AddressLimit - address;
}

bool walk_map(const MultibootInfo& info, bool available_pass) {
    uint32_t offset = 0;
    while (offset < info.mmap_length) {
        const uint32_t remaining = info.mmap_length - offset;
        if (remaining < sizeof(uint32_t)) return false;
        const auto* entry = reinterpret_cast<const MultibootMemoryMapEntry*>(info.mmap_addr + offset);
        if (entry->size < 20 || entry->size > remaining - 4) return false;
        if ((entry->type == 1u) == available_pass) {
            mark_range(entry->address, entry->length, available_pass);
        }
        offset += entry->size + 4;
    }
    return offset == info.mmap_length;
}

// Bootloader strings are retained conservatively, without unbounded scans.
void reserve_boot_string(uint32_t address) {
    if (address) reserve(address, 4096);
}

bool reserve_modules(const MultibootInfo& info) {
    if (!(info.flags & MultibootModulesFlag)) return true;
    if (!info.mods_count) return true;
    const uint64_t bytes = static_cast<uint64_t>(info.mods_count) * sizeof(MultibootModule);
    if (!valid_span(info.mods_addr, bytes) || info.mods_count > 4096) return false;
    reserve(info.mods_addr, bytes);
    const auto* modules = reinterpret_cast<const MultibootModule*>(info.mods_addr);
    for (uint32_t i = 0; i < info.mods_count; ++i) {
        if (modules[i].end < modules[i].start) return false;
        reserve(modules[i].start, modules[i].end - modules[i].start);
        reserve_boot_string(modules[i].string);
    }
    return true;
}

} // namespace

bool PhysicalMemory::init(uint32_t magic, const MultibootInfo* info) {
    Sync::IrqSpinGuard guard(physical_lock);
    if (initialized) return true;
    if (magic != MultibootBootMagic || !info || !(info->flags & MultibootMemoryMapFlag)) return false;
    if (!info->mmap_length || !valid_span(info->mmap_addr, info->mmap_length)) return false;
    volatile uint8_t* clear = page_map;
    for (uint32_t i = 0; i < sizeof(page_map); ++i) clear[i] = 0;
    managed_pages = 0;
    search_hint = 256;
    // Available RAM first, overlapping reserved regions second.
    if (!walk_map(*info, true) || !walk_map(*info, false)) return false;
    reserve(0, 0x100000u);
    const uintptr_t kernel_start = reinterpret_cast<uintptr_t>(__kernel_start);
    const uintptr_t kernel_end = reinterpret_cast<uintptr_t>(__kernel_end);
    if (kernel_end <= kernel_start) return false;
    reserve(kernel_start, kernel_end - kernel_start);
    reserve(reinterpret_cast<uintptr_t>(info), sizeof(MultibootInfo));
    reserve(info->mmap_addr, info->mmap_length);
    if (!reserve_modules(*info)) return false;
    if (info->flags & (1u << 2)) reserve_boot_string(info->cmdline);
    if (info->flags & (1u << 9)) reserve_boot_string(info->boot_loader_name);
    if (info->flags & (1u << 7)) reserve(info->drives_addr, info->drives_length);
    if (info->flags & (1u << 8)) reserve(info->config_table, 4096);
    if (info->flags & (1u << 10)) reserve(info->apm_table, 4096);
    if (info->flags & (1u << 11)) {
        reserve(info->vbe_control_info, 512);
        reserve(info->vbe_mode_info, 256);
        reserve(static_cast<uint32_t>(info->vbe_interface_seg) * 16u + info->vbe_interface_off, info->vbe_interface_len);
    }
    if (info->flags & MultibootFramebufferFlag) {
        reserve(info->framebuffer_addr, static_cast<uint64_t>(info->framebuffer_pitch) * info->framebuffer_height);
        if (info->framebuffer_type == 0) reserve(info->color_info.indexed.palette_addr, static_cast<uint32_t>(info->color_info.indexed.palette_num_colors) * 3u);
    }
    // Reserve Multiboot symbol metadata. ELF section payloads are handled below.
    if (info->flags & (1u << 4)) {
        reserve(info->syms[2], static_cast<uint64_t>(info->syms[0]) + info->syms[1]);
    }
    if (info->flags & (1u << 5)) {
        const uint64_t bytes = static_cast<uint64_t>(info->syms[0]) * info->syms[1];
        if (!valid_span(info->syms[2], bytes)) return false;
        reserve(info->syms[2], bytes);
        if (info->syms[1] < 40 || info->syms[0] > 4096) return false;
        for (uint32_t i = 0; i < info->syms[0]; ++i) {
            const auto* section = reinterpret_cast<const uint32_t*>(info->syms[2] + i * info->syms[1]);
            if (section[3] && section[5]) reserve(section[3], section[5]);
        }
    }
    initialized = managed_pages > 256;
    return initialized;
}

bool PhysicalMemory::ready() {
    Sync::IrqSpinGuard guard(physical_lock);
    return initialized;
}

#if defined(__x86_64__)
bool PhysicalMemory::reserved_range(uint64_t address, uint64_t bytes) {
    Sync::IrqSpinGuard guard(physical_lock);
    if (!initialized || address < 0x100000ULL || !bytes ||
        address >= AddressLimit || bytes > AddressLimit - address) return false;
    const uint32_t first = static_cast<uint32_t>(address >> 12);
    const uint32_t last = static_cast<uint32_t>((address + bytes - 1ULL) >> 12);
    for (uint32_t page = first; page <= last; ++page) {
        if (state(page) != Reserved) return false;
    }
    return true;
}
#endif
uintptr_t PhysicalMemory::allocate(uint32_t pages, uint32_t alignment_pages) {
    Sync::IrqSpinGuard guard(physical_lock);
    if (!initialized || !pages || pages > managed_pages || !alignment_pages ||
        alignment_pages > PageCount || (alignment_pages & (alignment_pages - 1u))) return 0;

    // Search from the hint, then wrap once to include earlier free pages.
    for (uint32_t pass = 0; pass < 2; ++pass) {
        uint32_t first = pass == 0 ? search_hint : 256u;
        const uint32_t limit = pass == 0 ? managed_pages : search_hint;
        if (first >= limit) continue;
        first = (first + alignment_pages - 1u) & ~(alignment_pages - 1u);
        while (first < limit && first <= managed_pages - pages) {
            uint32_t count = 0;
            while (count < pages && state(first + count) == Available) ++count;
            if (count == pages) {
                set_state(first, RunStart);
                for (uint32_t i = 1; i < pages; ++i) set_state(first + i, RunBody);
                search_hint = first + pages;
                if (search_hint >= managed_pages) search_hint = 256;
                return static_cast<uintptr_t>(first) << 12;
            }
            first = (first + count + 1u + alignment_pages - 1u) & ~(alignment_pages - 1u);
        }
    }
    return 0;
}

bool PhysicalMemory::release(uintptr_t address, uint32_t pages) {
    Sync::IrqSpinGuard guard(physical_lock);
    if (!initialized || !address || static_cast<uint64_t>(address) >= AddressLimit || (address & (PageSize - 1u)) || !pages) return false;
    const uint32_t first = static_cast<uint32_t>(address >> 12);
    if (first >= managed_pages || pages > managed_pages - first) return false;
    if (state(first) != RunStart) return false;
    for (uint32_t i = 1; i < pages; ++i) {
        if (state(first + i) != RunBody) return false;
    }
    // Reject a partial release of an allocation run.
    if (first + pages < managed_pages && state(first + pages) == RunBody) return false;
    for (uint32_t i = 0; i < pages; ++i) set_state(first + i, Available);
    if (first < search_hint) search_hint = first;
    return true;
}

PhysicalMemoryStats PhysicalMemory::stats() {
    Sync::IrqSpinGuard guard(physical_lock);
    PhysicalMemoryStats result = {};
    if (!initialized) return result;
    result.total_pages = managed_pages;
    for (uint32_t i = 0; i < managed_pages; ++i) {
        switch (state(i)) {
            case Available: ++result.free_pages; break;
            case Reserved: ++result.reserved_pages; break;
            default: ++result.allocated_pages; break;
        }
    }
    return result;
}

// Boot-only composite test: requires all other allocation callers quiescent.
// Do not hold the non-recursive allocator lock across public API calls.
bool PhysicalMemory::self_test() {
    if (!ready()) return false;
    const PhysicalMemoryStats before = stats();
    if (before.free_pages < 16) return false;
    bool ok = true;
    const uintptr_t a = allocate(1);
    const uintptr_t b = allocate(4, 4);
    const uintptr_t c = allocate(2);
    if (!a || !b || !c) ok = false;
    if (a && b && c) {
        if ((a & 4095u) || (b & 16383u) || (c & 4095u)) ok = false;
        const uint64_t ae = static_cast<uint64_t>(a) + PageSize;
        const uint64_t be = static_cast<uint64_t>(b) + 4u * PageSize;
        const uint64_t ce = static_cast<uint64_t>(c) + 2u * PageSize;
        if (!(ae <= b || be <= a)) ok = false;
        if (!(ae <= c || ce <= a)) ok = false;
        if (!(be <= c || ce <= b)) ok = false;
        volatile uint32_t* pa = reinterpret_cast<volatile uint32_t*>(a);
        volatile uint32_t* pb = reinterpret_cast<volatile uint32_t*>(b);
        volatile uint32_t* pc = reinterpret_cast<volatile uint32_t*>(c);
        *pa = 0x12345678u;
        pb[4095] = 0x87654321u;
        pc[2047] = 0xABCDEF01u;
        if (*pa != 0x12345678u || pb[4095] != 0x87654321u || pc[2047] != 0xABCDEF01u) ok = false;
        if (release(b, 2)) ok = false;
        if (release(b + PageSize, 3)) ok = false;
        if (release(a + 1, 1)) ok = false;
        if (stats().allocated_pages != before.allocated_pages + 7u) ok = false;
    }
    if (allocate(0) || allocate(PageCount + 1u) || allocate(1, 3)) ok = false;
    if (release(0, 1) || release(0x1000u, 1)) ok = false;
#if defined(__x86_64__)
    // An address above the managed physical limit must never alias a low page.
    if (a && release(a + 0x100000000ULL, 1)) ok = false;
#endif
    if (a && !release(a, 1)) ok = false;
    if (b && !release(b, 4)) ok = false;
    if (c && !release(c, 2)) ok = false;
    if (a && release(a, 1)) ok = false;
    const PhysicalMemoryStats after = stats();
    return ok && before.free_pages == after.free_pages &&
           before.reserved_pages == after.reserved_pages &&
           before.allocated_pages == after.allocated_pages;
}

} // namespace Memory
} // namespace YuanxiangOS
