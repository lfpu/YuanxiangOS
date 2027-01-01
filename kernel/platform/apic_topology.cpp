#include "apic_topology.h"

namespace YuanxiangOS::Platform {

bool validate_ioapic_ranges(const IoApicRange* ranges, uint32_t count) {
    if (!ranges || !count || count > Boot::ACPI::MaxIoControllers) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& current = ranges[i];
        if (!current.physical_address || (current.physical_address & 0xfffULL) ||
            current.physical_address > UINT64_MAX - 4096 ||
            !current.redirection_count || current.redirection_count > MaxIoApicPins ||
            !current.version || current.version == 0xffu) return false;
        const uint64_t end = uint64_t(current.gsi_base) + current.redirection_count;
        if (end > 0x100000000ULL) return false;
        for (uint32_t j = 0; j < i; ++j) {
            const auto& other = ranges[j];
            const uint64_t other_end = uint64_t(other.gsi_base) + other.redirection_count;
            if (current.id == other.id || current.physical_address == other.physical_address ||
                (uint64_t(current.gsi_base) < other_end && uint64_t(other.gsi_base) < end)) return false;
        }
    }
    return true;
}

bool resolve_apic_route(const Boot::ACPI::InterruptTopology& topology,
                        const IoApicRange* ranges, uint32_t count,
                        uint8_t irq, ApicRoute& route) {
    route = {};
    if (!validate_ioapic_ranges(ranges, count) || count != topology.io_controller_count) return false;
    // Hardware ranges must correspond exactly to the validated firmware entries.
    for (uint32_t i = 0; i < count; ++i) {
        bool matched = false;
        for (uint32_t j = 0; j < topology.io_controller_count; ++j) {
            const auto& firmware = topology.io_controllers[j];
            if (firmware.apic_id == ranges[i].id && firmware.address == ranges[i].physical_address &&
                firmware.gsi_base == ranges[i].gsi_base) matched = true;
        }
        if (!matched) return false;
    }
    uint32_t gsi = 0;
    bool active_low = false, level = false;
    if (!Boot::ACPI::resolve_isa_irq(topology, irq, gsi, active_low, level)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (gsi < ranges[i].gsi_base || uint64_t(gsi) >= uint64_t(ranges[i].gsi_base) + ranges[i].redirection_count) continue;
        route = {gsi, i, gsi - ranges[i].gsi_base, active_low, level};
        return true;
    }
    return false;
}

}
