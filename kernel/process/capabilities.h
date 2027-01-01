#ifndef YUANXIANGOS_PROCESS_CAPABILITIES_H
#define YUANXIANGOS_PROCESS_CAPABILITIES_H

#include <stdint.h>

namespace YuanxiangOS::Process {

// Supervisor-owned permissions. These values are internal to the kernel,
// are not manifest flags and cannot be supplied by a user syscall.
using CapabilityMask = uint32_t;

namespace Capability {
constexpr CapabilityMask None = 0;
constexpr CapabilityMask ServiceInspect = 1u << 0;
constexpr CapabilityMask ServiceControl = 1u << 1;
constexpr CapabilityMask LogInspect = 1u << 2;
constexpr CapabilityMask ApplicationLaunch = 1u << 3;
// Restricted application execution authority for verified shell workers.
constexpr CapabilityMask CliApplicationLaunch = 1u << 4;
// Marks an explicitly authorized remote management worker. This is never
// local Terminal authority and must not propagate to ordinary applications.
constexpr CapabilityMask RemoteManagement = 1u << 5;
constexpr CapabilityMask Known = ServiceInspect | ServiceControl | LogInspect | ApplicationLaunch | CliApplicationLaunch | RemoteManagement;

constexpr bool valid(CapabilityMask mask) {
    return (mask & ~Known) == 0;
}

constexpr bool permits(CapabilityMask granted, CapabilityMask required) {
    return valid(granted) && valid(required) && required != None &&
           (granted & required) == required;
}
}

}
#endif
