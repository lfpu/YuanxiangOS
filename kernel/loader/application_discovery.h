#ifndef GRAPHOS_APPLICATION_DISCOVERY_H
#define GRAPHOS_APPLICATION_DISCOVERY_H

#include <stdint.h>

namespace GraphOS {
namespace Loader {

struct DiscoveryResult {
    uint32_t discovered;
    uint32_t registered;
    uint32_t rejected;
};

// Discover trusted boot applications in /Applications after FS initialization.
// The caller must initialize ApplicationManager before invoking discovery.
DiscoveryResult discover_applications();

// Exercise load, query, duplicate rejection and unload before GUI startup.
// No application instances may be running during this test.
bool module_self_test();

} // namespace Loader
} // namespace GraphOS

#endif
