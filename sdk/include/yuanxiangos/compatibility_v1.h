#ifndef YUANXIANGOS_SDK_COMPATIBILITY_V1_H
#define YUANXIANGOS_SDK_COMPATIBILITY_V1_H

#include "module_abi.h"
#include "application.h"
#include "app_event.h"
#include "app_services.h"

// Frozen native compatibility contract for trusted AMD64 modules.
// Both kernel and module must use the same frozen V1 type definitions.
namespace YuanxiangOS {
namespace ModuleABI {

inline HostInfo compatibility_host_info() {
    return {
        Magic, Version, sizeof(HostInfo), CompatibilityVersion,
        sizeof(Application), sizeof(ApplicationContext), sizeof(AppServices),
        sizeof(AppEvent), sizeof(DrawContext), sizeof(ApplicationDescriptor)
    };
}

inline bool compatible_host(const HostInfo* host) {
    if (!host) return false;
    const HostInfo expected = compatibility_host_info();
    return host->magic == expected.magic &&
           host->abi_version == expected.abi_version &&
           host->struct_size == expected.struct_size &&
           host->compatibility_version == expected.compatibility_version &&
           host->application_size == expected.application_size &&
           host->context_size == expected.context_size &&
           host->services_size == expected.services_size &&
           host->event_size == expected.event_size &&
           host->draw_context_size == expected.draw_context_size &&
           host->descriptor_size == expected.descriptor_size;
}

static_assert(sizeof(void*) == 8, "YuanxiangOS native AMD64 pointer layout");
static_assert(sizeof(Application) == 8, "Application AMD64 ABI layout");
static_assert(sizeof(ApplicationContext) == 24, "ApplicationContext AMD64 ABI layout");
static_assert(sizeof(AppServices) == 112, "AppServices AMD64 ABI layout");
static_assert(sizeof(AppEvent) == 44, "AppEvent ABI layout");
static_assert(sizeof(DrawContext) == 16, "DrawContext ABI layout");
static_assert(sizeof(ApplicationDescriptor) == 120, "ApplicationDescriptor AMD64 ABI layout");

} // namespace ModuleABI
} // namespace YuanxiangOS

#endif
