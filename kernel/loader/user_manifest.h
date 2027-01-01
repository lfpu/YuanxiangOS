#ifndef YUANXIANGOS_KERNEL_USER_MANIFEST_H
#define YUANXIANGOS_KERNEL_USER_MANIFEST_H

#include "../../sdk/include/yuanxiangos/user_manifest.h"

namespace YuanxiangOS {
namespace Loader {

class UserManifest {
public:
    // Parse and validate metadata without executing any application instructions.
    static bool read(const void* image, uint32_t bytes, UserABI::Manifest& manifest);
    static bool validate(const UserABI::Manifest& manifest);
    static bool self_test();
};

}
}

#endif
