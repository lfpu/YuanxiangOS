#include "acpi_madt.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
constexpr uint32_t FixedBytes = HeaderBytes + 8;

uint16_t u16(const uint8_t* p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}
uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint64_t u64(const uint8_t* p) { return uint64_t(u32(p)) | (uint64_t(u32(p + 4)) << 32); }

bool valid_apic_address(uint64_t address) {
    return address && !(address & 0xfffULL) && address <= UINT64_MAX - 4096;
}

bool valid_interrupt_flags(uint16_t flags) {
    const uint16_t polarity = flags & 3u;
    const uint16_t trigger = (flags >> 2) & 3u;
    return !(flags & 0xfff0u) && polarity != 2u && trigger != 2u;
}

bool add_cpu(InterruptTopology& topology, uint32_t uid, uint32_t id, uint32_t flags, bool x2apic) {
    if (topology.cpu_count >= MaxLocalControllers || (flags & ~3u)) return false;
    if (id == UINT32_MAX || (!x2apic && id == 0xffu)) return false;
    for (uint32_t i = 0; i < topology.cpu_count; ++i) {
        const auto& cpu = topology.cpus[i];
        if (cpu.processor_uid == uid || cpu.apic_id == id) return false;
    }
    const bool enabled = (flags & 1u) != 0;
    topology.cpus[topology.cpu_count++] = {uid, id, enabled, (flags & 2u) != 0, x2apic};
    if (enabled) ++topology.enabled_cpu_count;
    return true;
}

bool add_io(InterruptTopology& topology, uint8_t id, uint32_t address, uint32_t gsi) {
    if (topology.io_controller_count >= MaxIoControllers || !valid_apic_address(address)) return false;
    for (uint32_t i = 0; i < topology.io_controller_count; ++i) {
        const auto& io = topology.io_controllers[i];
        if (io.apic_id == id || io.address == address || io.gsi_base == gsi) return false;
    }
    topology.io_controllers[topology.io_controller_count++] = {id, address, gsi};
    return true;
}

bool add_override(InterruptTopology& topology, uint8_t bus, uint8_t irq, uint32_t gsi, uint16_t flags) {
    if (bus != 0 || irq >= 16 || !valid_interrupt_flags(flags) || topology.override_count >= MaxInterruptOverrides) return false;
    for (uint32_t i = 0; i < topology.override_count; ++i) {
        if (topology.overrides[i].source_irq == irq) return false;
    }
    topology.overrides[topology.override_count++] = {irq, gsi, flags};
    return true;
}

bool parse(const Table& source, PhysicalRead read, void* context, InterruptTopology& topology) {
    if (!read || source.length < FixedBytes || source.length > MaxMadtBytes || source.address > UINT64_MAX - source.length) return false;
    Table verified{};
    if (!validate_table(read, context, source.address, verified) || verified.length != source.length ||
        verified.signature[0] != 'A' || verified.signature[1] != 'P' || verified.signature[2] != 'I' || verified.signature[3] != 'C') return false;
    uint8_t fixed[8]{};
    if (!read(context, source.address + HeaderBytes, fixed, sizeof(fixed))) return false;
    topology.local_apic_address = u32(fixed);
    const uint32_t flags = u32(fixed + 4);
    if (flags & ~1u) return false;
    topology.legacy_pic_present = (flags & 1u) != 0;
    bool address_override = false;
    for (uint32_t offset = FixedBytes; offset < source.length;) {
        uint8_t entry[255]{};
        const uint32_t remaining = source.length - offset;
        if (remaining < 2 || !read(context, source.address + offset, entry, 2)) return false;
        const uint8_t type = entry[0];
        const uint32_t length = entry[1];
        if (length < 2 || length > remaining || !read(context, source.address + offset, entry, length)) return false;
        if (entry[0] != type || entry[1] != length) return false;
        switch (type) {
            case 0: // Processor Local APIC
                if (length != 8 || !add_cpu(topology, entry[2], entry[3], u32(entry + 4), false)) return false;
                break;
            case 1: // I/O APIC
                if (length != 12 || entry[3] || !add_io(topology, entry[2], u32(entry + 4), u32(entry + 8))) return false;
                break;
            case 2: // Interrupt Source Override
                if (length != 10 || !add_override(topology, entry[2], entry[3], u32(entry + 4), u16(entry + 8))) return false;
                break;
            case 5: // Local APIC Address Override
                if (length != 12 || address_override || u16(entry + 2) || !valid_apic_address(u64(entry + 4))) return false;
                topology.local_apic_address = u64(entry + 4);
                address_override = true;
                break;
            case 9: // Processor Local x2APIC
                if (length != 16 || u16(entry + 2) || !add_cpu(topology, u32(entry + 12), u32(entry + 4), u32(entry + 8), true)) return false;
                break;
            default:
                // Includes NMI descriptions, which are not configured yet.
                ++topology.unknown_entry_count;
                break;
        }
        offset += length;
    }
    if (!valid_apic_address(topology.local_apic_address) || !topology.enabled_cpu_count) return false;
    for (uint32_t i = 0; i < topology.io_controller_count; ++i) {
        if (topology.io_controllers[i].address == topology.local_apic_address) return false;
    }
    return true;
}
}

bool parse_madt(const Table& table, PhysicalRead read, void* context, InterruptTopology& output) {
    output = {};
    if (parse(table, read, context, output)) return true;
    output = {};
    return false;
}

bool resolve_isa_irq(const InterruptTopology& topology, uint8_t irq, uint32_t& gsi, bool& active_low, bool& level_triggered) {
    if (irq >= 16 || topology.override_count > MaxInterruptOverrides) return false;
    gsi = irq;
    active_low = level_triggered = false;
    for (uint32_t i = 0; i < topology.override_count; ++i) {
        const auto& route = topology.overrides[i];
        if (route.source_irq != irq) continue;
        if (!valid_interrupt_flags(route.flags)) return false;
        gsi = route.gsi;
        active_low = (route.flags & 3u) == 3u;
        level_triggered = ((route.flags >> 2) & 3u) == 3u;
        return true;
    }
    return true;
}

}
