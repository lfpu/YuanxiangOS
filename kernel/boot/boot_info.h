#ifndef YUANXIANGOS_BOOT_INFO_H
#define YUANXIANGOS_BOOT_INFO_H

#include <stdint.h>
#include "../multiboot.h"
#include "boot_mode.h"

namespace YuanxiangOS {
namespace Boot {

constexpr uint32_t Multiboot2Magic = 0x36D76289u;
constexpr uint32_t MaxMemoryRanges = 512;
constexpr uint32_t MaxModules = 16;
constexpr uint32_t MaxBootInfoBytes = 4u * 1024u * 1024u;
constexpr uint64_t BootstrapAddressLimit = 0x100000000ULL;

struct BootState {
    uintptr_t raw_address;
    uint32_t raw_size;
    uint32_t firmware_bits;
    uint32_t memory_ranges;
    uint32_t modules;
    bool framebuffer_available;
    bool boot_services_active;
};

// Normalize a GRUB Multiboot2 handoff into the existing kernel boot view.
// Called once, before any physical allocator or graphics initialization.
// All normalized arrays and strings reside in kernel-owned static storage.
bool normalize(uint32_t magic, uintptr_t address);
const MultibootInfo* info();
const BootState& state();
Mode mode();

// Validated RSDP copy owned by the kernel. Null when firmware information
// is absent or invalid. Prefer ACPI 2.0+ over the legacy ACPI 1.0 tag.
const uint8_t* acpi_rsdp(uint32_t& bytes);

// Capture legacy low-memory metadata before permanent paging removes
// the null page. Read-only observation, not a RAM ownership grant.
bool capture_legacy_memory_bounds();
bool legacy_memory_bounds(uint16_t& conventional_kib, uint16_t& ebda_segment);

}
}

#endif
