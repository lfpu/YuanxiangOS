#ifndef GRAPHOS_BOOT_MODULES_H
#define GRAPHOS_BOOT_MODULES_H

#include <stdint.h>

namespace GraphOS {
namespace Loader {

constexpr uint32_t MaxBootApplications = 16;
constexpr uint32_t BootApplicationNameCapacity = 32;

struct BootApplication {
    char name[BootApplicationNameCapacity];
    const uint8_t* data;
    uint32_t size;
};

class BootModules {
public:
    // Import trusted application files supplied by GRUB Multiboot modules.
    // Module command lines must contain a single basename ending in .gapp.
    // PMM must retain all module payload pages for the lifetime of the FS.
    static bool init();
    static uint32_t count();
    static const BootApplication* at(uint32_t index);
};

} // namespace Loader
} // namespace GraphOS

#endif
