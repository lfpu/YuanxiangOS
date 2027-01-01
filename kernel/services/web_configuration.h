#ifndef YUANXIANGOS_KERNEL_WEB_CONFIGURATION_H
#define YUANXIANGOS_KERNEL_WEB_CONFIGURATION_H

#include "web_configuration_slot.h"

#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
namespace YuanxiangOS::Services::WebDeployment {
inline WebConfigurationSlot configuration_slot{};
}
#endif

#endif
