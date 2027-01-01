#include "acpi_memory.h"
#include "boot_info.h"
#include "../memory/virtual_memory.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
constexpr uint64_t Limit = 0x100000000ULL;
constexpr uint32_t MaxMapBytes = 514u * 24u;

// Narrow compatibility policy for the verified legacy QEMU BIOS fixture.
// Never enable generic access to reserved physical memory.
bool legacy_qemu_span(const MultibootInfo& info, uint64_t address, uint32_t bytes) {
#ifndef YUANXIANGOS_ACPI_QEMU_FIXTURE
    (void)info;
    (void)address;
    (void)bytes;
    return false;
#else
    if (Boot::state().firmware_bits != 0 || Boot::info() != &info) return false;
    uint32_t length = 0;
    const uint8_t* rsdp = Boot::acpi_rsdp(length);
    if (!rsdp || length != 20 || rsdp[15] != 0) return false;
    const char oem[] = "BOCHS ";
    for (unsigned i = 0; i != 6; ++i) if (rsdp[9 + i] != static_cast<uint8_t>(oem[i])) return false;
    uint32_t root = 0;
    for (unsigned i = 0; i != 4; ++i) root |= uint32_t(rsdp[16 + i]) << (8u * i);
    constexpr uint64_t Start = 0x1ffe0000ULL;
    constexpr uint64_t End = 0x20000000ULL;
    if (root < Start || root >= End || address < Start || address >= End || !bytes || bytes > End - address) return false;
    return true;
#endif
}
}

bool firmware_span(const MultibootInfo& info, uint64_t address, uint32_t bytes) {
    if (!(info.flags & MultibootMemoryMapFlag) || !info.mmap_addr || !info.mmap_length || info.mmap_length > MaxMapBytes) return false;
    if (!address || !bytes || address >= Limit || bytes > Limit - address) return false;
    if (uint64_t(info.mmap_addr) + info.mmap_length > Limit) return false;
    const uint64_t end = address + bytes;
    bool covered = false;
    uint32_t offset = 0;
    while (offset < info.mmap_length) {
        const uint32_t remaining = info.mmap_length - offset;
        if (remaining < sizeof(MultibootMemoryMapEntry)) return false;
        const auto* entry = reinterpret_cast<const MultibootMemoryMapEntry*>(uintptr_t(info.mmap_addr) + offset);
        if (entry->size < 20 || entry->size > remaining - 4u) return false;
        const uint64_t start = entry->address;
        const uint64_t length = entry->length;
        if (length > UINT64_MAX - start) return false;
        const uint64_t finish = start + length;
        if (length && start < end && finish > address) {
            if (entry->type != 3u && entry->type != 4u) {
            if (entry->type != 2u || start != 0x1ffe0000ULL || length != 0x20000ULL || !legacy_qemu_span(info, address, bytes)) return false;
        }
            if (start <= address && finish >= end) covered = true;
        }
        offset += entry->size + 4u;
    }
    return covered;
}

bool read_firmware(void* context, uint64_t address, void* output, uint32_t bytes) {
    if (!context || !output) return false;
    const auto& info = *static_cast<const MultibootInfo*>(context);
    if (!firmware_span(info, address, bytes)) return false;
    using Memory::VirtualMemory;
    const uintptr_t root = VirtualMemory::kernel_directory();
    if (!root) return false;
    const uint64_t end = address + bytes;
    // Validate every page before reading any firmware bytes.
    for (uint64_t page = address & ~0xfffULL; page < end; page += 4096u) {
        const auto mapping = VirtualMemory::translate(root, static_cast<uintptr_t>(page));
        if (!mapping.present || mapping.user || mapping.physical != page) return false;
    }
    auto* destination = static_cast<uint8_t*>(output);
    const auto* source = reinterpret_cast<const volatile uint8_t*>(static_cast<uintptr_t>(address));
    for (uint32_t i = 0; i != bytes; ++i) destination[i] = source[i];
    return true;
}
}
