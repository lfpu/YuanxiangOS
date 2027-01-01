#ifndef YUANXIANGOS_USER_SSH_H
#define YUANXIANGOS_USER_SSH_H
#include "syscall.h"

#if defined(__x86_64__)
namespace YuanxiangOS::UserABI::SSH {
constexpr uint32_t ConfigurationVersion = 1;
struct Configuration {
    uint32_t version;
    uint32_t port;
    uint8_t authorized_key[32];
    uint8_t host_seed[32];
    uint8_t host_public[32];
};
static_assert(sizeof(Configuration) == 104, "SSH configuration ABI");

// Public service status contains no credential material.
enum class ServiceState : uint32_t {
    Stopped, Starting, Running, Stopping, Failed
};
struct ServiceStatus {
    uint32_t configured;
    uint32_t enabled;
    uint32_t state;
    uint32_t pid;
    uint32_t port;
    uint32_t exit_code;
    uint32_t network_ready;
};
static_assert(sizeof(ServiceStatus) == 28, "SSH service status ABI");

inline int32_t service_status(ServiceStatus& out) {
    return invoke(Call::SSHServiceStatus, reinterpret_cast<uintptr_t>(&out), sizeof(out));
}

// Restricted to the kernel-authorized local Terminal process.
// A successful request is queued; callers must query status for completion.
inline int32_t service_enable(bool enabled) {
    return invoke(Call::SSHServiceControl, enabled ? 1u : 0u);
}

// Only the trusted, kernel-authorized SSH service may retrieve this once.
inline int32_t get_configuration(Configuration& config) {
    return invoke(Call::SSHGetConfiguration, reinterpret_cast<uintptr_t>(&config), sizeof(config));
}
}
#endif
#endif
