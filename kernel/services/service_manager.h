#ifndef YUANXIANGOS_SERVICE_MANAGER_H
#define YUANXIANGOS_SERVICE_MANAGER_H

#include "service_registry.h"

namespace YuanxiangOS::Services::Manager {

constexpr ServiceId SSH = 1;
constexpr ServiceId NetworkService = 2;
constexpr ServiceId LoggingService = 3;
constexpr ServiceId IdentityService = 4;
constexpr ServiceId WatchdogService = 5;
constexpr ServiceId HTTP = 6;

// Trusted boot initialization. Registration is sealed before runtime entry.
bool initialize();
bool ready();
uint32_t count();
bool enumerate(uint32_t index, ServiceId& id, const char*& name);
bool inspect(ServiceId id, ServiceStatus& output);

// Internal kernel API, not an authorization boundary.
// Callers exposing this operation to user mode must enforce permissions.
// Requests are queued by the service adapter, not executed in IRQ context.
bool request_enabled(ServiceId id, bool enabled);

// Called only from the serialized core runtime main context.
void poll();

}
#endif
