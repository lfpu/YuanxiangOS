#ifndef YUANXIANGOS_ACPI_MADT_H
#define YUANXIANGOS_ACPI_MADT_H

#include "acpi_tables.h"

namespace YuanxiangOS::Boot::ACPI {

constexpr uint32_t MaxLocalControllers = 256;
constexpr uint32_t MaxIoControllers = 16;
constexpr uint32_t MaxInterruptOverrides = 16;
constexpr uint32_t MaxMadtBytes = 65536;

struct LocalController {
    uint32_t processor_uid;
    uint32_t apic_id;
    bool enabled;
    bool online_capable;
    bool x2apic;
};

struct IoController {
    uint8_t apic_id;
    uint32_t address;
    uint32_t gsi_base;
};

struct InterruptOverride {
    uint8_t source_irq;
    uint32_t gsi;
    uint16_t flags;
};

struct InterruptTopology {
    uint64_t local_apic_address;
    bool legacy_pic_present;
    uint32_t cpu_count;
    uint32_t enabled_cpu_count;
    uint32_t io_controller_count;
    uint32_t override_count;
    uint32_t unknown_entry_count;
    LocalController cpus[MaxLocalControllers];
    IoController io_controllers[MaxIoControllers];
    InterruptOverride overrides[MaxInterruptOverrides];
};

// Parse checksum-validated MADT data through the existing physical read
// boundary. This describes firmware topology, not initialized hardware.
// A malformed or unsupported table leaves output empty.
bool parse_madt(const Table& table, PhysicalRead read, void* context, InterruptTopology& output);

// Resolve ISA routing metadata. No controller register access occurs here.
bool resolve_isa_irq(const InterruptTopology& topology, uint8_t irq,
                     uint32_t& gsi, bool& active_low, bool& level_triggered);

}
#endif
