#include "virtual_memory.h"
#include "paging64.h"
#include "physical_memory.h"
#include "../sync/irq_spinlock.h"
#include "address_space_owners.h"
#include "../platform/cpu_local_access64.h"
#include "../boot/boot_info.h"

extern "C" uint8_t __text_start[], __text_end[];
extern "C" uint8_t __rodata_start[], __rodata_end[];

namespace YuanxiangOS {
namespace Memory {
namespace {
using namespace Paging64;
constexpr uint32_t MaxSpaces = 64;
uintptr_t root = 0;
Smp::AddressSpaceOwners spaces[MaxSpaces]{};
// AddressSpace(30) -> PhysicalMemory(40). Never wait for an IPI,
// block or schedule while owning this metadata lock. Hardware activity
// and data-frame lifetimes require a separate ownership protocol.
Sync::SpinLock address_space_lock;
Sync::AtomicU32 initialized;
bool device_nx_enabled = false;
uint64_t device_physical_limit = 0;

// Discover CPU physical-address width and enable NX only when supported.
// Ordinary RAM allocation remains limited to PhysicalLimit.
bool initialize_device_cpu_capabilities() {
    uint32_t a = 0x80000000u, b, c = 0, d;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    const uint32_t maximum = a;
    if (maximum < 0x80000008u) return false;
    a = 0x80000008u; c = 0;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    const uint32_t bits = a & 0xffu;
    if (bits < 32 || bits > 52) return false;
    device_physical_limit = 1ULL << bits;
    a = 0x80000001u; c = 0;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    if (d & (1u << 20)) {
        uint32_t low, high;
        asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0xc0000080u));
        low |= 1u << 11;
        asm volatile("wrmsr" :: "a"(low), "d"(high), "c"(0xc0000080u) : "memory");
        device_nx_enabled = true;
    }
    return true;
}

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

// All registry lookups require address_space_lock.
Smp::AddressSpaceOwners* find_space(uintptr_t address) {
    if (!address) return nullptr;
    for (auto& entry : spaces) {
        if (entry.directory() == address) return &entry;
    }
    return nullptr;
}

bool known_space(uintptr_t address) {
    const auto* entry = find_space(address);
    return entry && !entry->retiring();
}

bool editable_space(uintptr_t address, uintptr_t current) {
    const auto identity = Platform::CpuLocal::current_identity();
    const auto* entry = find_space(address);
    if (!identity.valid || !entry || !entry->can_edit(identity.id)) return false;
    // Reject an untracked local CR3 rather than accepting an inconsistent
    // owner record. Ordinary VMM callers must use activate/activate_kernel.
    return entry->owned_by(identity.id) == (current == address);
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

// Boot-only initialization, before secondary CPU publication.
bool VirtualMemory::initialize() {
    if (initialized.load_acquire()) return true;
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
    // Preallocate the entire bounded device-window page-table hierarchy.
    // No device leaves are present until a validated resource is mapped.
    // All future address spaces share this hierarchy from creation time.
    if (initialize_device_cpu_capabilities()) {
        for (uintptr_t p = DeviceWindowStart; p < DeviceWindowEnd; p += (1ULL << ShiftL2)) {
            if (!leaf(root, p, false, true)) {
                discard_root();
                return false;
            }
        }
    }
    load_root(root);
    uint64_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 1ULL << 16;
    asm volatile("mov %0, %%cr0" :: "r"(cr0) : "memory");
    initialized.store_release(1);
    return true;
}

bool VirtualMemory::ready() { return initialized.load_acquire() != 0; }
uintptr_t VirtualMemory::kernel_directory() { return ready() ? root : 0; }

uintptr_t VirtualMemory::active_directory() {
    uintptr_t value;
    asm volatile("mov %%cr3, %0" : "=r"(value));
    return value & AddressMask;
}

bool VirtualMemory::create(AddressSpace& space) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    if (space.directory) return false;
    uint32_t slot = 0;
    while (slot < MaxSpaces && spaces[slot].directory()) ++slot;
    if (slot == MaxSpaces) return false;
    const uintptr_t directory = allocate_table();
    if (!directory) return false;
    // Share supervisor mappings, never private user page tables.
    table(directory)[0] = table(root)[0];
    table(directory)[DeviceSlot] = table(root)[DeviceSlot];
    if (!spaces[slot].initialize(directory)) {
        PhysicalMemory::release(directory);
        return false;
    }
    space.directory = directory;
    return true;
}

bool VirtualMemory::destroy(AddressSpace& space) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    auto* owner = find_space(space.directory);
    if (!owner || active_directory() == space.directory || !owner->begin_retirement()) return false;
    // Retirement is irreversible until all page-table frames are released.
    // On any failure retain the registry entry and reject future activation.
    auto& user_slot = table(space.directory)[UserSlot];
    if (user_slot & Present) {
        if (!release_tree(user_slot & AddressMask, 3)) return false;
        user_slot = 0;
    }
    if (!PhysicalMemory::release(space.directory)) return false;
    if (!owner->finish_retirement()) return false;
    space.directory = 0;
    return true;
}

bool VirtualMemory::map(AddressSpace& space, uintptr_t address, uintptr_t physical, bool writable) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    // Ordinary mappings may change only when inactive or owned locally.
    if (!editable_space(space.directory, active_directory()) || !user_address(address) || !aligned(address) ||
        !physical || !aligned(physical) || physical >= PhysicalLimit) return false;
    auto* entry = leaf(space.directory, address, true, true);
    if (!entry || (*entry & Present)) return false;
    *entry = physical | Present | User | (writable ? Writable : 0ULL);
    if (active_directory() == space.directory) invalidate(address);
    return true;
}

bool VirtualMemory::unmap(AddressSpace& space, uintptr_t address, uintptr_t& physical) {
    physical = 0;
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    // Remote hardware ownership excludes ordinary leaf and table removal.
    if (!editable_space(space.directory, active_directory()) || !user_address(address) || !aligned(address)) return false;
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

namespace {
// Caller owns address_space_lock for the complete software page walk.
// A returned mapping is a snapshot, not a data-frame lifetime pin.
PageMapping translate_locked(uintptr_t directory, uintptr_t address) {
    PageMapping result{};
    if (!VirtualMemory::ready() || !canonical(address) || !directory ||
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

} // namespace

PageMapping VirtualMemory::translate(uintptr_t directory, uintptr_t address) {
    if (!ready()) return {};
    Sync::IrqSpinGuard guard(address_space_lock);
    return translate_locked(directory, address);
}

bool VirtualMemory::supervisor_executable(uintptr_t directory, uintptr_t address) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    const auto mapping = translate_locked(directory, address);
    if (!mapping.present || mapping.user) return false;
    constexpr uint32_t shifts[] = {ShiftL4, ShiftL3, ShiftL2, ShiftL1};
    uintptr_t current = directory;
    for (uint32_t depth = 0; depth < 4; ++depth) {
        const uint64_t entry = table(current)[index(address, shifts[depth])];
        if (!(entry & Present) || (entry & NoExecute)) return false;
        if (depth == 3) return true;
        if (entry & LargePage) return false;
        current = entry & AddressMask;
    }
    return false;
}

namespace {
constexpr uint32_t DeviceWindowPages = DeviceWindowBytes / PageSize;
uint64_t device_pages[DeviceWindowPages]{};

// The complete normalized firmware map retains 64-bit physical addresses.
// A device resource may overlap a reserved aperture, but never RAM,
// ACPI reclaimable memory, NVS, bad memory or an unknown memory type.
bool high_device_span(uint64_t physical, uint64_t bytes) {
    if (!device_physical_limit || !device_nx_enabled || physical < PhysicalLimit ||
        physical >= device_physical_limit || !bytes || bytes > device_physical_limit - physical) return false;
    const uint64_t first = physical & ~0xfffULL;
    const uint64_t end = (physical + bytes + PageSize - 1ULL) & ~0xfffULL;
    if (end <= first || end > device_physical_limit || end - first > DeviceWindowBytes) return false;
    const auto* info = Boot::info();
    if (!info || !(info->flags & MultibootMemoryMapFlag) || !info->mmap_addr ||
        !info->mmap_length || info->mmap_length > 514u * sizeof(MultibootMemoryMapEntry)) return false;
    if (uint64_t(info->mmap_addr) + info->mmap_length > PhysicalLimit) return false;
    uint32_t offset = 0;
    while (offset < info->mmap_length) {
        const uint32_t remaining = info->mmap_length - offset;
        if (remaining < sizeof(MultibootMemoryMapEntry)) return false;
        const auto* range = reinterpret_cast<const MultibootMemoryMapEntry*>(uintptr_t(info->mmap_addr) + offset);
        if (range->size < 20 || range->size > remaining - 4u || range->length > UINT64_MAX - range->address) return false;
        const uint64_t finish = range->address + range->length;
        if (range->length && range->address < end && finish > first && range->type != 2u) return false;
        offset += range->size + 4u;
    }
    return true;
}
}

uintptr_t VirtualMemory::map_device_mmio(uint64_t physical, uint64_t bytes) {
    if (!ready()) return 0;
    Sync::IrqSpinGuard guard(address_space_lock);
    // Shared device mappings remain subject to the existing boot/runtime
    // publication contract. Software serialization is not a shootdown.
    if (active_directory() != root || !high_device_span(physical, bytes)) return 0;
    const uint64_t first = physical & ~0xfffULL;
    const uint32_t displacement = static_cast<uint32_t>(physical - first);
    const uint32_t pages = static_cast<uint32_t>((displacement + bytes + PageSize - 1ULL) / PageSize);
    // Reuse an existing contiguous mapping if it covers the entire request.
    for (uint32_t i = 0; i <= DeviceWindowPages - pages; ++i) {
        uint32_t matched = 0;
        while (matched < pages && device_pages[i + matched] == first + uint64_t(matched) * PageSize) ++matched;
        if (matched == pages) return DeviceWindowStart + uintptr_t(i) * PageSize + displacement;
    }
    // Reject partial aliases. Callers should map a complete resource once,
    // then derive individual register pointers within that resource.
    const uint64_t end = first + uint64_t(pages) * PageSize;
    for (uint32_t i = 0; i < DeviceWindowPages; ++i) {
        if (device_pages[i] >= first && device_pages[i] < end) return 0;
    }
    uint32_t start = DeviceWindowPages;
    for (uint32_t i = 0; i <= DeviceWindowPages - pages; ++i) {
        uint32_t count = 0;
        while (count < pages && !device_pages[i + count]) ++count;
        if (count == pages) { start = i; break; }
        i += count;
    }
    if (start == DeviceWindowPages) return 0;
    const uintptr_t address = DeviceWindowStart + uintptr_t(start) * PageSize;
    // The hierarchy was allocated during VMM initialization. Validate every
    // destination leaf before publishing any mapping; no allocation can fail
    // during the publication pass.
    for (uint32_t i = 0; i < pages; ++i) {
        const auto* entry = leaf(root, address + uintptr_t(i) * PageSize, false, false);
        if (!entry || (*entry & Present)) return 0;
    }
    constexpr uint64_t flags = Present | Writable | CacheDisable | WriteThrough | NoExecute;
    for (uint32_t i = 0; i < pages; ++i) {
        const uintptr_t va = address + uintptr_t(i) * PageSize;
        const uint64_t pa = first + uint64_t(i) * PageSize;
        *leaf(root, va, false, false) = pa | flags;
        device_pages[start + i] = pa;
        invalidate(va);
    }
    return address + displacement;
}

bool VirtualMemory::mmio_mapping(uintptr_t address) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    if (!root || !address) return false;
    const bool device_window = address >= DeviceWindowStart && address < DeviceWindowEnd;
    if (!device_window && address >= PhysicalLimit) return false;
    const auto mapping = translate_locked(root, address);
    if (!mapping.present || mapping.user || !mapping.writable) return false;
    if (device_window) {
        const uint32_t slot = static_cast<uint32_t>((address - DeviceWindowStart) / PageSize);
        if (!device_pages[slot] || mapping.physical != device_pages[slot] + (address & (PageSize - 1u))) return false;
    } else if (mapping.physical != address) return false;
    const auto* entry = leaf(root, address, false, false);
    if (!entry) return false;
    constexpr uint64_t Required = Present | Writable | CacheDisable | WriteThrough;
    return (*entry & Required) == Required && !(*entry & User) && !(*entry & (1ULL << 7)) &&
           (!device_window || (*entry & NoExecute));
}

namespace {
// Caller owns address_space_lock throughout the entire validation.
bool validate_user_range_locked(const AddressSpace& space, uintptr_t address, uint32_t bytes, bool write) {
    if (!known_space(space.directory) || !bytes || !user_address(address) ||
        bytes > UserEnd - address) return false;
    const uintptr_t first = address & AddressMask;
    const uintptr_t last = (address + bytes - 1ULL) & AddressMask;
    for (uintptr_t page = first;; page += PageSize) {
        const auto mapping = translate_locked(space.directory, page);
        if (!mapping.present || !mapping.user || (write && !mapping.writable)) return false;
        if (page == last) return true;
    }
}

// Hold the same metadata lock across validation and copying. A remote
// destroy or unmap cannot invalidate the physical translation between
// these operations. No callback, allocation or blocking call is allowed.
bool transfer_user_locked(const AddressSpace& space, uintptr_t address,
                          void* output, const void* input, uint32_t bytes,
                          bool write) {
    if (!editable_space(space.directory, VirtualMemory::active_directory()) ||
        !validate_user_range_locked(space, address, bytes, write)) return false;
    auto* out = static_cast<uint8_t*>(output);
    const auto* in = static_cast<const uint8_t*>(input);
    while (bytes) {
        const auto page = translate_locked(space.directory, address);
        const uint32_t remaining = PageSize - (address & (PageSize-1u));
        const uint32_t count = bytes < remaining ? bytes : remaining;
        if (write) {
            auto* target = reinterpret_cast<volatile uint8_t*>(page.physical);
            for (uint32_t i=0; i<count; ++i) target[i] = in[i];
            in += count;
        } else {
            const auto* source = reinterpret_cast<const volatile uint8_t*>(page.physical);
            for (uint32_t i=0; i<count; ++i) out[i] = source[i];
            out += count;
        }
        address += count;
        bytes -= count;
    }
    return true;
}
} // namespace

bool VirtualMemory::validate_user_range(const AddressSpace& space, uintptr_t address, uint32_t bytes, bool write) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    return validate_user_range_locked(space, address, bytes, write);
}

bool VirtualMemory::copy_from_user(const AddressSpace& space, void* destination,
                                  uintptr_t source, uint32_t bytes) {
    if (!ready() || !destination || !bytes || bytes > MaxUserTransferBytes) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    return transfer_user_locked(space, source, destination, nullptr, bytes, false);
}

bool VirtualMemory::copy_to_user(const AddressSpace& space, uintptr_t destination,
                                const void* source, uint32_t bytes) {
    if (!ready() || !source || !bytes || bytes > MaxUserTransferBytes) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    return transfer_user_locked(space, destination, nullptr, source, bytes, true);
}

bool VirtualMemory::activate(const AddressSpace& space) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    const auto identity = Platform::CpuLocal::current_identity();
    if (!identity.valid) return false;
    const uintptr_t previous = active_directory();
    auto* next = find_space(space.directory);
    auto* old = previous == root ? nullptr : find_space(previous);
    if (!next || !next->can_enter(identity.id)) return false;
    if (previous != root && (!old || !old->owned_by(identity.id))) return false;
    if (next->owned_by(identity.id) != (previous == space.directory)) return false;
    // Reserve destination before CR3 changes. Release the previous owner
    // only after the hardware switch has completed, under the same lock.
    if (!next->enter(identity.id)) return false;
    load_root(space.directory);
    if (old && old != next && !old->leave(identity.id)) return false;
    return true;
}

void VirtualMemory::activate_kernel() {
    if (!ready()) return;
    Sync::IrqSpinGuard guard(address_space_lock);
    const uintptr_t previous = active_directory();
    const auto identity = Platform::CpuLocal::current_identity();
    auto* old = previous == root ? nullptr : find_space(previous);
    // Restoring the kernel directory is always safe. If ownership cannot
    // be proved, retain the old record rather than freeing remote state.
    load_root(root);
    if (old && identity.valid && old->owned_by(identity.id))
        old->leave(identity.id);
}

#if defined(YUANXIANGOS_SMP_FIXTURE)
bool VirtualMemory::fixture_reserve_shared(const AddressSpace& space) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    if (active_directory() != root) return false;
    auto* owner = find_space(space.directory);
    return owner && owner->reserve_shared();
}

bool VirtualMemory::fixture_release_shared(const AddressSpace& space) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(address_space_lock);
    if (active_directory() != root) return false;
    auto* owner = find_space(space.directory);
    return owner && owner->release_shared();
}
#endif

namespace {
// Test only page-table metadata. Never access a synthetic MMIO address.
bool device_window_self_test() {
    if (VirtualMemory::map_device_mmio(0, PageSize)) return false;
    if (VirtualMemory::map_device_mmio(PhysicalLimit - PageSize, PageSize)) return false;
    if (VirtualMemory::map_device_mmio(UINT64_MAX - 7u, 16)) return false;
    if (VirtualMemory::map_device_mmio(PhysicalLimit, 0)) return false;
    if (VirtualMemory::map_device_mmio(PhysicalLimit, DeviceWindowBytes + 1)) return false;
    if (device_physical_limit && VirtualMemory::map_device_mmio(device_physical_limit, PageSize)) return false;
    if (!device_physical_limit) return true;
    if (VirtualMemory::translate(root, DeviceWindowStart).present) return false;
    const auto before = PhysicalMemory::stats();
    AddressSpace test{};
    if (!VirtualMemory::create(test)) return false;
    bool ok = table(test.directory)[DeviceSlot] == table(root)[DeviceSlot];
    ok = ok && !(table(root)[DeviceSlot] & User);
    ok = ok && !VirtualMemory::translate(test.directory, DeviceWindowStart).present;
    ok = ok && !VirtualMemory::validate_user_range(test, DeviceWindowStart, 1, false);
    ok = ok && !VirtualMemory::map(test, DeviceWindowStart, PageSize, true);
    if (device_physical_limit > PhysicalLimit) {
        auto* entry = leaf(root, DeviceWindowStart, false, false);
        if (!entry || (*entry & Present)) {
            ok = false;
        } else {
            const uint64_t synthetic = PhysicalLimit;
            *entry = synthetic | Present | Writable | CacheDisable | WriteThrough |
                     (device_nx_enabled ? NoExecute : 0ULL);
            const auto kernel_map = VirtualMemory::translate(root, DeviceWindowStart);
            const auto user_map = VirtualMemory::translate(test.directory, DeviceWindowStart);
            ok = ok && kernel_map.present && kernel_map.writable && !kernel_map.user && kernel_map.physical == synthetic;
            ok = ok && user_map.present && user_map.writable && !user_map.user && user_map.physical == synthetic;
            ok = ok && ((*entry & (CacheDisable | WriteThrough)) == (CacheDisable | WriteThrough));
            ok = ok && (!device_nx_enabled || (*entry & NoExecute));
            *entry = 0;
            invalidate(DeviceWindowStart);
            ok = ok && !VirtualMemory::translate(test.directory, DeviceWindowStart).present;
        }
    }
    if (!VirtualMemory::destroy(test)) return false;
    const auto after = PhysicalMemory::stats();
    return ok && before.free_pages == after.free_pages && before.allocated_pages == after.allocated_pages;
}
}

// Composite boot-only test. All other VMM users must be quiescent.
// Public API calls acquire the non-recursive lock independently.
bool VirtualMemory::self_test() {
    if (!ready() || active_directory() != root) return false;
    if (!device_window_self_test()) return false;
    uint64_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    if ((cr0 & 0x80010000ULL) != 0x80010000ULL) return false;
    if (translate(root, 0).present || translate(root, UserStart).present) return false;
    if (translate(root, 0x0000800000000000ULL).present) return false;
    const auto text = translate(root, reinterpret_cast<uintptr_t>(__text_start));
    const auto ro = translate(root, reinterpret_cast<uintptr_t>(__rodata_start));
    if (!text.present || text.user || text.writable || !ro.present || ro.user || ro.writable) return false;
    if (!supervisor_executable(root, reinterpret_cast<uintptr_t>(__text_start)) ||
        supervisor_executable(root, 0) || supervisor_executable(root, UserStart)) return false;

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
} // namespace YuanxiangOS
