#ifndef GRAPHOS_KERNEL_WEB_CONFIGURATION_H
#define GRAPHOS_KERNEL_WEB_CONFIGURATION_H

#include "web_configuration_slot.h"

#if defined(GRAPHOS_WEB_MANAGEMENT_FIXTURE)
namespace GraphOS::Services::WebDeployment {
inline WebConfigurationSlot configuration_slot{};
}
#endif

#endif
