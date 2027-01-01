#ifndef YUANXIANGOS_APPLICATION_REGISTRY_H
#define YUANXIANGOS_APPLICATION_REGISTRY_H

#include "../apps/application.h"
#include "../fs.h"
#include "user_manifest.h"
#include "../security/sha256.h"

namespace YuanxiangOS::Loader {

// Boot-lifetime immutable executable catalog. Independent of GUI windows.
// Registration never grants capabilities or supervisor launch authority.
// All operations are serialized by the trusted BSP main-context caller.
class ApplicationRegistry {
public:
    static constexpr uint32_t Capacity = 32;

    struct Entry {
        const FS::Entry* executable;
        const uint8_t* image;
        uint32_t bytes;
        UserABI::Manifest manifest;
        uint8_t digest[Security::Sha256::DigestBytes];
    };

    ApplicationRegistry() = default;
    ApplicationRegistry(const ApplicationRegistry&) = delete;
    ApplicationRegistry& operator=(const ApplicationRegistry&) = delete;

    Result register_executable(const FS::Entry& executable, AppId* registered_id = nullptr);
    const Entry* find(AppId id) const;
    const Entry* find_executable(const FS::Entry* executable) const;
    const Entry* find_command(const char* command) const;
    const Entry* at(uint32_t index) const;
    uint32_t count() const { return count_; }

    // Revalidate the recorded image identity immediately before execution.
    bool verify_identity(const Entry& entry) const;

private:
    Entry entries_[Capacity]{};
    uint32_t count_ = 0;
};

// Shared catalog. Its records and their addresses remain stable for boot lifetime.
ApplicationRegistry& application_registry();

}
#endif
