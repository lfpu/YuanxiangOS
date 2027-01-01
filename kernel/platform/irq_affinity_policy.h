#ifndef YUANXIANGOS_PLATFORM_IRQ_AFFINITY_POLICY_H
#define YUANXIANGOS_PLATFORM_IRQ_AFFINITY_POLICY_H

#include "cpu_runtime_table.h"

namespace YuanxiangOS::Platform::IrqAffinity {

// External interrupt ownership remains on the BSP until the destination
// CPU has an independently validated interrupt and driver service context.
// A discovered or parked AP is not an authorized device IRQ destination.
// This policy does not apply to directed SMP startup or runtime IPIs.
inline bool resolve_bsp(const CpuRuntime::Table& table,
                        uint32_t requested_logical_id,
                        uint32_t cpuid_bsp_id,
                        uint32_t probed_apic_id,
                        uint32_t executing_apic_id,
                        uint32_t& destination) noexcept {
    destination=UINT32_MAX;
    if (!table.initialized() || requested_logical_id!=0 ||
        cpuid_bsp_id>=255u || probed_apic_id!=cpuid_bsp_id ||
        executing_apic_id!=cpuid_bsp_id || table.online_count()!=1)
        return false;
    const auto* entry=table.get(requested_logical_id);
    if (!entry || entry->logical_id!=0 ||
        entry->state!=CpuRuntime::State::BootstrapOnline ||
        entry->apic_id!=cpuid_bsp_id ||
        table.find_apic_id(cpuid_bsp_id)!=0)
        return false;
    destination=entry->apic_id;
    return true;
}

}
#endif
