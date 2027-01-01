#ifndef YUANXIANGOS_APPLICATION_DISCOVERY_H
#define YUANXIANGOS_APPLICATION_DISCOVERY_H

#include <stdint.h>

namespace YuanxiangOS {
namespace Loader {

struct DiscoveryResult {
    uint32_t discovered;
    uint32_t registered;
    uint32_t rejected;
};

// Discover immutable Ring3 boot executables independently of presentation.
// Invoke after FS initialization in trusted BSP main context.
DiscoveryResult discover_executables();

// Install GUI presentation adapters for registered executable identities.
// The caller must initialize ApplicationManager before invoking discovery.
DiscoveryResult discover_applications();

// Exercise load, query, duplicate rejection and unload before GUI startup.
// No application instances may be running during this test.
bool module_self_test();

} // namespace Loader
} // namespace YuanxiangOS

#endif
