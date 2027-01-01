#ifndef YUANXIANGOS_PLATFORM_APIC_TOPOLOGY_H
#define YUANXIANGOS_PLATFORM_APIC_TOPOLOGY_H

#include <stdint.h>
#include "../boot/acpi_madt.h"

namespace YuanxiangOS::Platform {

struct IoApicRange {
    uint8_t id;
    uint64_t physical_address;
    uint32_t gsi_base;
    uint32_t redirection_count;
    uint8_t version;
};

struct ApicRoute {
    uint32_t gsi;
    uint32_t controller_index;
    uint32_t pin;
    bool active_low;
    bool level_triggered;
};

constexpr uint32_t MaxIoApicPins = 120;

// Validate hardware-reported IOAPIC ranges before programming routes.
// The indirect register selector is 8-bit; 120 entries fit 0x10..0xff.
bool validate_ioapic_ranges(const IoApicRange* ranges, uint32_t count);

// Resolve firmware ISA overrides against actual hardware GSI ranges.
// A valid MADT alone is insufficient to authorize a controller write.
bool resolve_apic_route(const Boot::ACPI::InterruptTopology& topology,
                        const IoApicRange* ranges, uint32_t count,
                        uint8_t irq, ApicRoute& route);

}
#endif
