#ifndef YUANXIANGOS_SUPERVISED_MANIFEST_H
#define YUANXIANGOS_SUPERVISED_MANIFEST_H

#include "user_manifest.h"

namespace YuanxiangOS::Loader {

// Metadata validation is an additional launch constraint, never an authority.
// Callers must independently enforce executable identity and supervisor policy.
inline bool validate_supervised_manifest(const void* image, uint32_t bytes,
                                         uint32_t expected_id,
                                         UserABI::ApplicationType expected_type) {
    using namespace UserABI;
    if (expected_type != ApplicationType::Service &&
        expected_type != ApplicationType::Internal &&
        expected_type != ApplicationType::Diagnostic) return false;
    Manifest manifest{};
    return UserManifest::read(image, bytes, manifest) &&
           manifest.app_id == expected_id &&
           manifest.application_type == expected_type &&
           manifest.launch_policy == LaunchPolicy::SupervisorOnly;
}

}
#endif
