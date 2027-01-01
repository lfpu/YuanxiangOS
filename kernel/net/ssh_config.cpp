#include "ssh_config.h"

namespace YuanxiangOS::Net::SSHConfig {
namespace {
Configuration stored = {};
uint32_t owner = 0;
bool configured = false;
bool consumed = false;

void wipe(Configuration& value) {
    volatile uint8_t* bytes = reinterpret_cast<volatile uint8_t*>(&value);
    for (uint32_t i = 0; i != sizeof(value); ++i) bytes[i] = 0;
}
bool nonzero(const uint8_t* data) {
    uint8_t bits = 0;
    for (unsigned i = 0; i != 32; ++i) bits |= data[i];
    return bits != 0;
}
}

bool provision(const Configuration& config) {
    if (configured || owner || config.version != Version || !config.port || config.port > 65535u) return false;
    if (!nonzero(config.authorized_key) || !nonzero(config.host_seed) || !nonzero(config.host_public)) return false;
    stored = config;
    configured = true;
    consumed = false;
    return true;
}

bool bind_owner(uint32_t pid) {
    if (!configured || consumed || owner || !pid) return false;
    owner = pid;
    return true;
}

bool peek(uint32_t pid, Configuration& output) {
    wipe(output);
    if (!configured || consumed || !pid || pid != owner) return false;
    output = stored;
    return true;
}

bool consume(uint32_t pid) {
    if (!configured || consumed || !pid || pid != owner) return false;
    wipe(stored);
    consumed = true;
    return true;
}

bool take(uint32_t pid, Configuration& output) {
    if (!peek(pid, output)) return false;
    if (!consume(pid)) {
        wipe(output);
        return false;
    }
    return true;
}

void release_owner(uint32_t pid) {
    if (pid && pid == owner) clear();
}

void clear() {
    wipe(stored);
    configured = false;
    consumed = false;
    owner = 0;
}
}

namespace YuanxiangOS::Net::SSHConfig {
namespace {
bool empty_config(const Configuration& config) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&config);
    uint8_t bits = 0;
    for (uint32_t i = 0; i != sizeof(config); ++i) bits |= bytes[i];
    return bits == 0;
}
}

bool self_test() {
    // Run only before service provisioning and process authorization.
    if (configured || owner || consumed) return false;
    Configuration fixture = {}, output = {};
    bool ok = !bind_owner(100) && !take(100, output);
    fixture.version = Version;
    fixture.port = 2222;
    // Synthetic configuration bytes, never used as cryptographic keys.
    fixture.authorized_key[0] = 1;
    fixture.host_seed[0] = 2;
    fixture.host_public[0] = 3;
    const uint32_t invalid_ports[] = {0, 65536u, UINT32_MAX};
    for (uint32_t port : invalid_ports) {
        fixture.port = port;
        if (provision(fixture)) ok = false;
    }
    fixture.port = 2222;
    fixture.version = Version + 1;
    if (provision(fixture)) ok = false;
    fixture.version = Version;
    fixture.host_seed[0] = 0;
    if (provision(fixture)) ok = false;
    fixture.host_seed[0] = 2;
    if (!provision(fixture)) ok = false;
    if (provision(fixture) || bind_owner(0) || take(100, output)) ok = false;
    if (!bind_owner(100) || bind_owner(200) || bind_owner(100)) ok = false;
    output.host_seed[0] = 99;
    if (take(200, output) || !empty_config(output)) ok = false;
    release_owner(200);
    if (consume(200)) ok = false;
    if (!peek(100, output) || output.host_seed[0] != 2) ok = false;
    if (!peek(100, output) || output.host_seed[0] != 2) ok = false;
    // A failed user-memory copy must leave the configuration available.
    wipe(output);
    if (!take(100, output)) ok = false;
    if (output.version != Version || output.port != 2222 || output.authorized_key[0] != 1 || output.host_seed[0] != 2 || output.host_public[0] != 3) ok = false;
    if (!empty_config(stored)) ok = false;
    if (take(100, output) || !empty_config(output)) ok = false;
    if (provision(fixture) || bind_owner(200)) ok = false;
    release_owner(100);
    if (!provision(fixture) || !bind_owner(200)) ok = false;
    release_owner(200);
    if (take(200, output) || !empty_config(stored)) ok = false;
    clear();
    wipe(fixture);
    wipe(output);
    return ok;
}
}
