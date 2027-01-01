#ifndef YUANXIANGOS_SSH_CONFIG_H
#define YUANXIANGOS_SSH_CONFIG_H
#include <stdint.h>

namespace YuanxiangOS::Net::SSHConfig {
constexpr uint32_t Version = 1;
constexpr uint32_t ConfigBytes = 104;

struct Configuration {
    uint32_t version;
    uint32_t port;
    uint8_t authorized_key[32];
    uint8_t host_seed[32];
    uint8_t host_public[32];
};
static_assert(sizeof(Configuration) == ConfigBytes, "SSH configuration ABI");

// Trusted kernel provisioning only. Never publish through the public FS.
bool provision(const Configuration& config);
bool bind_owner(uint32_t pid);
bool peek(uint32_t pid, Configuration& output);
bool consume(uint32_t pid);
bool take(uint32_t pid, Configuration& output);
void release_owner(uint32_t pid);
void clear();
bool self_test();
}
#endif
