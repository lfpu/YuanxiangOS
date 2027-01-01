#include "hpet_probe.h"
#include "cpu_topology.h"
#include "../boot/boot_info.h"
#include "../boot/acpi_hpet.h"
#include "../boot/acpi_memory.h"
#include "../memory/device_mmio.h"
#include "../port.h"

namespace YuanxiangOS::Platform::HpetProbe {
namespace {
Status current_status = Status::Uninitialized;
Info discovered = {};

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

void hex(uint64_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[19] = {'0','x'};
    for (unsigned i = 0; i < 16; ++i)
        text[i + 2] = digits[(value >> (60u - i * 4u)) & 15u];
    log(text);
}

void decimal(uint32_t value) {
    char text[11] = {};
    unsigned pos = 10;
    do { text[--pos] = char('0' + value % 10u); value /= 10u; } while (value);
    log(text + pos);
}

bool fail(Status reason, const char* message) {
    current_status = reason;
    discovered = {};
    log(message);
    log("[HPET-PROBE] PIT CLOCK RETAINED\r\n");
    return false;
}

bool safe_mapping(uint64_t address) {
    if (!Memory::validate_device_mmio(address, Memory::PageSize)) return false;
    const auto root = Memory::VirtualMemory::kernel_directory();
    if (!root || Memory::VirtualMemory::active_directory() != root) return false;
    const auto mapping = Memory::VirtualMemory::translate(root, static_cast<uintptr_t>(address));
    if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != address)
        return false;
    // Restrict initial discovery to the conventional HPET hardware aperture.
    // Arbitrary reserved pages are not sufficient evidence of device identity.
    if (address < 0xfed00000ULL || address >= 0xfed04000ULL) return false;
    const auto* topology = CpuTopology::interrupt_topology();
    if (topology) {
        if (address == topology->local_apic_address) return false;
        for (uint32_t i = 0; i < topology->io_controller_count; ++i)
            if (address == topology->io_controllers[i].address) return false;
    }
    return true;
}

uint32_t read32(uintptr_t base, uint32_t offset) {
    return *reinterpret_cast<const volatile uint32_t*>(base + offset);
}
}

bool initialize() {
    if (current_status != Status::Uninitialized) return current_status == Status::Ready;
    uint32_t rsdp_bytes = 0;
    const auto* rsdp = Boot::acpi_rsdp(rsdp_bytes);
    const auto* boot_info = Boot::info();
    Boot::ACPI::Table root = {}, table = {}, duplicate = {};
    void* context = const_cast<MultibootInfo*>(boot_info);
    if (!rsdp || !boot_info || !Boot::ACPI::find_root(rsdp, rsdp_bytes, Boot::ACPI::read_firmware, context, root))
        return fail(Status::AcpiUnavailable, "[HPET-PROBE] ACPI ROOT UNAVAILABLE\r\n");
    if (!Boot::ACPI::find_table(root, Boot::ACPI::read_firmware, context, "HPET", 0, table))
        return fail(Status::TableUnavailable, "[HPET-PROBE] TABLE UNAVAILABLE\r\n");
    Boot::ACPI::HpetDescription description = {};
    if (Boot::ACPI::find_table(root, Boot::ACPI::read_firmware, context, "HPET", 1, duplicate))
        return fail(Status::InvalidTable, "[HPET-PROBE] DUPLICATE TABLE REJECTED\r\n");
    if (!Boot::ACPI::parse_hpet(Boot::ACPI::read_firmware, context, table, description)) {
        log("[HPET-PROBE] TABLE LENGTH="); decimal(table.length); log("\r\n");
        uint8_t raw[56] = {};
        if (table.length == sizeof(raw) && Boot::ACPI::read_firmware(context, table.address, raw, sizeof(raw))) {
            uint32_t id = 0;
            uint64_t address = 0;
            for (unsigned i = 0; i < 4; ++i) id |= uint32_t(raw[36 + i]) << (8u * i);
            for (unsigned i = 0; i < 8; ++i) address |= uint64_t(raw[44 + i]) << (8u * i);
            log("[HPET-PROBE] RAW BLOCK ID="); hex(id); log("\r\n");
            log("[HPET-PROBE] RAW GAS SPACE="); decimal(raw[40]); log("\r\n");
            log("[HPET-PROBE] RAW GAS WIDTH="); decimal(raw[41]); log("\r\n");
            log("[HPET-PROBE] RAW GAS OFFSET="); decimal(raw[42]); log("\r\n");
            log("[HPET-PROBE] RAW GAS ACCESS="); decimal(raw[43]); log("\r\n");
            log("[HPET-PROBE] RAW GAS ADDRESS="); hex(address); log("\r\n");
            log("[HPET-PROBE] RAW SEQUENCE="); decimal(raw[52]); log("\r\n");
            log("[HPET-PROBE] RAW MINIMUM TICK="); decimal(uint32_t(raw[53]) | (uint32_t(raw[54]) << 8)); log("\r\n");
            log("[HPET-PROBE] RAW PAGE PROTECTION="); decimal(raw[55]); log("\r\n");
        }
        return fail(Status::InvalidTable, "[HPET-PROBE] TABLE REJECTED\r\n");
    }
    if (!safe_mapping(description.address))
        return fail(Status::UnsafeMapping, "[HPET-PROBE] MMIO REJECTED\r\n");
    const uintptr_t base = static_cast<uintptr_t>(description.address);
    // General capabilities and configuration registers only. Never write.
    const uint32_t block_id = read32(base, 0x00);
    const uint32_t period = read32(base, 0x04);
    const uint32_t configuration = read32(base, 0x10);
    const uint8_t revision = static_cast<uint8_t>(block_id);
    const uint8_t timers = static_cast<uint8_t>(((block_id >> 8) & 31u) + 1u);
    if (block_id == UINT32_MAX || configuration == UINT32_MAX ||
        block_id != description.block_id || !revision || revision == 0xffu ||
        !period || period > 100000000u || timers < 3 ||
        (configuration & ~3u) || ((configuration & 2u) && !(block_id & (1u << 15))))
        return fail(Status::InvalidCapabilities, "[HPET-PROBE] CAPABILITIES REJECTED\r\n");
    discovered = {description.address, period, block_id, revision, timers,
                  (block_id & (1u << 13)) != 0, (block_id & (1u << 15)) != 0,
                  (configuration & 1u) != 0, (configuration & 2u) != 0};
    current_status = Status::Ready;
    log("[HPET-PROBE] BASE="); hex(discovered.physical_address); log("\r\n");
    log("[HPET-PROBE] BLOCK ID="); hex(block_id); log("\r\n");
    log("[HPET-PROBE] PERIOD FS="); decimal(period); log("\r\n");
    log("[HPET-PROBE] TIMER COUNT="); decimal(timers); log("\r\n");
    log(discovered.counter_64bit ? "[HPET-PROBE] COUNTER WIDTH=64\r\n" : "[HPET-PROBE] COUNTER WIDTH=32\r\n");
    log(discovered.counter_enabled ? "[HPET-PROBE] COUNTER ENABLE OBSERVED\r\n" : "[HPET-PROBE] COUNTER DISABLE OBSERVED\r\n");
    log(discovered.legacy_enabled ? "[HPET-PROBE] LEGACY ENABLE OBSERVED\r\n" : "[HPET-PROBE] LEGACY DISABLE OBSERVED\r\n");
    log("[HPET-PROBE] READ ONLY DISCOVERY READY\r\n");
    log("[HPET-PROBE] PIT CLOCK RETAINED\r\n");
    return true;
}

Status status() { return current_status; }
const Info* info() { return current_status == Status::Ready ? &discovered : nullptr; }
}
