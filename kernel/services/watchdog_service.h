#ifndef YUANXIANGOS_WATCHDOG_SERVICE_H
#define YUANXIANGOS_WATCHDOG_SERVICE_H

#include "service_registry.h"
#include "watchdog_policy.h"

namespace YuanxiangOS::Services::Watchdog {

void checkpoint();
void on_pit_interrupt();
Progress snapshot();
void poll();
ServiceStatus status();
bool request_enabled(bool enabled);

}
#endif
