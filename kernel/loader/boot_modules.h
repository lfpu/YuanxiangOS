#ifndef YUANXIANGOS_BOOT_MODULES_H
#define YUANXIANGOS_BOOT_MODULES_H

#include <stdint.h>

namespace YuanxiangOS {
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
    // Module command lines must contain a single basename ending in .xap.
    // PMM must retain all module payload pages for the lifetime of the FS.
    static bool init();
    // Private deployment configuration; never exported as a filesystem entry.
    // Copies the configuration once and wipes the original boot module payload.
    static bool take_ssh_configuration(void* destination, uint32_t bytes);
    static uint32_t count();
    static const BootApplication* at(uint32_t index);
};

} // namespace Loader
} // namespace YuanxiangOS

#endif
