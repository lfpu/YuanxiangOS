#ifndef GRAPHOS_HTTP_SERVICE_MANAGER_H
#define GRAPHOS_HTTP_SERVICE_MANAGER_H

#include "../../services/service_registry.h"

namespace GraphOS::Net::HTTPService {

// Trusted BSP main-context operations only. Boot policy is immutable.
void initialize();
void poll();
bool request_enabled(bool enabled);
Services::ServiceStatus status();

}
#endif
