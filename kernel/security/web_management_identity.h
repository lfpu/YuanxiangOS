#ifndef YUANXIANGOS_WEB_MANAGEMENT_IDENTITY_H
#define YUANXIANGOS_WEB_MANAGEMENT_IDENTITY_H

#include "sha256.h"
#include "../process/capabilities.h"

namespace YuanxiangOS::Security {

// WebManagement must never inherit the local Terminal's control authority.
inline Process::CapabilityMask web_management_capabilities(
    const void* image, uint32_t bytes, uint32_t trusted_bytes,
    const uint8_t* trusted_digest) {
    if (!image || !bytes || !trusted_digest || bytes != trusted_bytes)
        return Process::Capability::None;
    uint8_t actual[Sha256::DigestBytes]{};
    if (!Sha256::digest(image, bytes, actual) ||
        !Sha256::equal(actual, trusted_digest))
        return Process::Capability::None;
    return Process::Capability::ServiceInspect;
}

}
#endif
