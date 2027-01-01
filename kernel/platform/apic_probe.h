#ifndef YUANXIANGOS_PLATFORM_APIC_PROBE_H
#define YUANXIANGOS_PLATFORM_APIC_PROBE_H

#include "apic_topology.h"

namespace YuanxiangOS::Platform::ApicProbe {

enum class Status : uint8_t {
    Uninitialized,
    TopologyUnavailable,
    UnsupportedCpu,
    UnsupportedApicMode,
    UnsafeMapping,
    IdentityMismatch,
    InvalidController,
    InvalidRouting,
    Ready
};

struct LocalApicInfo {
    uint64_t physical_address;
    uint32_t id;
    uint8_t version;
    uint8_t maximum_lvt;
    bool hardware_enabled;
    bool software_enabled;
};

// Discover controller identity and routing capacity without enabling APIC,
// modifying redirection entries, starting APs or changing interrupt delivery.
bool initialize();
Status status();
const LocalApicInfo* local();
uint32_t io_controller_count();
const IoApicRange* io_controller(uint32_t index);
bool resolve_legacy_irq(uint8_t irq, ApicRoute& route);

}
#endif
