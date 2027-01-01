#ifndef YUANXIANGOS_NETWORK_MANAGER_H
#define YUANXIANGOS_NETWORK_MANAGER_H

#include "service_registry.h"

namespace YuanxiangOS::Services::Network {

enum class Health : uint32_t {
    NoAdapter = 1,
    StackUnavailable = 2,
    LinkDown = 3,
    WaitingAddress = 4,
    Ready = 5
};

struct Snapshot {
    Health health;
    bool adapter_present;
    bool stack_ready;
    bool connected;
    uint32_t address;
    uint32_t netmask;
    uint32_t gateway;
    uint64_t transitions;
};

void initialize();
void poll();
Snapshot snapshot();
ServiceStatus status();
bool request_enabled(bool enabled);

}
#endif
