#ifndef YUANXIANGOS_APPLICATION_EXECUTION_POLICY_H
#define YUANXIANGOS_APPLICATION_EXECUTION_POLICY_H

#include "application_registry.h"

namespace YuanxiangOS::Loader {

// Ordinary launch paths never acquire supervisor authority from metadata.
// Privileged supervisors retain their independent executable identity checks
// and resource provisioning responsibilities.
class ApplicationExecutionPolicy {
public:
    static Result ordinary(const ApplicationRegistry& registry, AppId id,
                           uint32_t mode, uint32_t arguments) {
        using namespace UserABI;
        if (mode != GuiMode && mode != CliMode) return Result::PermissionDenied;
        const auto* entry = registry.find(id);
        if (!entry) return Result::NotFound;
        const auto& manifest = entry->manifest;
        if (manifest.launch_policy == LaunchPolicy::SupervisorOnly)
            return Result::PermissionDenied;
        if (manifest.application_type != ApplicationType::Gui &&
            manifest.application_type != ApplicationType::Cli &&
            manifest.application_type != ApplicationType::DualMode)
            return Result::PermissionDenied;
        if (!(manifest.execution_modes & mode)) return Result::Unsupported;
        if (arguments > manifest.max_arguments) return Result::InvalidArgument;
        if (!registry.verify_identity(*entry)) return Result::PermissionDenied;
        return Result::Ok;
    }

    // Metadata and identity consistency only, not an authorization decision.
    // The actual trusted supervisor must independently authorize execution.
    static bool supervisor_identity_matches(const ApplicationRegistry& registry,
                                            AppId id, UserABI::ApplicationType type,
                                            const FS::Entry* executable) {
        using namespace UserABI;
        if (type != ApplicationType::Service && type != ApplicationType::Internal &&
            type != ApplicationType::Diagnostic) return false;
        const auto* entry = registry.find(id);
        return entry && entry->executable == executable &&
               entry->manifest.application_type == type &&
               entry->manifest.launch_policy == LaunchPolicy::SupervisorOnly &&
               registry.verify_identity(*entry);
    }
};

}
#endif
