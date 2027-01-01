#ifndef YUANXIANGOS_MODULE_MANAGER_H
#define YUANXIANGOS_MODULE_MANAGER_H

#include "elf_loader.h"

namespace YuanxiangOS {
namespace Loader {

struct ModuleStatus {
    AppId app_id;
    uintptr_t image_address;
    uint32_t image_bytes;
    uint32_t abi_version;
    bool loaded;
};

// Trusted native modules only. Structural ELF validation is not sandboxing.
// Calls must execute in the kernel main context, outside app callbacks.
class ModuleManager {
public:
    static constexpr uint32_t Capacity = 16;

    // Load a trusted native AMD64 ELF64 module and register its application descriptor.
    // On failure, release loader-owned pages and leave the registry unchanged.
    static Result load_and_register(const void* data, uint32_t size, AppId* out_id);

    // Unregister an inactive application before releasing its executable image.
    // V2 requires a quiescent registry: no live application instances,
    // callbacks, drawing operation or deferred lifecycle requests.
    // Invoke only at startup or an explicitly synchronized shell boundary.
    static Result unload(AppId id);

    static bool query(AppId id, ModuleStatus* out);
    static uint32_t loaded_count();
};

} // namespace Loader
} // namespace YuanxiangOS

#endif
