#ifndef GRAPHOS_IDENTITY_SERVICE_H
#define GRAPHOS_IDENTITY_SERVICE_H

#include "service_registry.h"
#include "../process/capabilities.h"

namespace GraphOS::Services::Identity {

struct Statistics {
    uint64_t verified;
    uint64_t rejected;
};

bool initialize();
Process::CapabilityMask authorize_terminal(const void* image, uint32_t bytes);
Statistics statistics();
void poll();
ServiceStatus status();
bool request_enabled(bool enabled);

}
#endif
