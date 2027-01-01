#ifndef YUANXIANGOS_PLATFORM_CPU_TOPOLOGY_H
#define YUANXIANGOS_PLATFORM_CPU_TOPOLOGY_H

#include <stdint.h>
#include "../boot/acpi_madt.h"
#include "cpu_runtime_table.h"

namespace YuanxiangOS::Platform::CpuTopology {

enum class Status : uint8_t {
    Uninitialized,
    AcpiUnavailable,
    MadtUnavailable,
    InvalidMadt,
    BspNotFound,
    Ready
};

struct CpuFeatures {
    bool apic;
    bool x2apic;
    bool msr;
    bool tsc;
    bool invariant_tsc;
    uint32_t bsp_apic_id;
    uint8_t physical_address_bits;
};

// Discovery only. No APIC register writes, AP startup or SMP scheduling.
bool initialize();
Status status();
const CpuFeatures& features();
const Boot::ACPI::InterruptTopology* interrupt_topology();
uint32_t discovered_cpu_count();
uint32_t enabled_cpu_count();
uint32_t running_cpu_count();
const CpuRuntime::Table& runtime_table();
#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
// BSP-only startup accounting. These operations never enable scheduling.
bool begin_ap_startup(uint32_t logical_id, uint32_t apic_id);
bool confirm_ap_parked(uint32_t logical_id, uint32_t apic_id);
bool mark_ap_startup_uncertain(uint32_t logical_id, uint32_t apic_id);
void report_ap_startup_state();
#endif

}
#endif
