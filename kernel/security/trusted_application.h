#ifndef YUANXIANGOS_TRUSTED_APPLICATION_H
#define YUANXIANGOS_TRUSTED_APPLICATION_H

#include "sha256.h"
#include "../process/capabilities.h"

namespace YuanxiangOS::Security {

// Executable identity is established by exact size and SHA-256 digest.
// A filename, App ID or manifest flag alone cannot grant authority.
inline Process::CapabilityMask executable_capabilities(
    const void* image, uint32_t bytes, uint32_t trusted_bytes,
    const uint8_t* trusted_digest,
    Process::CapabilityMask granted = Process::Capability::ServiceInspect | Process::Capability::ServiceControl) {
    if (!image || !bytes || !trusted_digest || bytes != trusted_bytes)
        return Process::Capability::None;
    uint8_t actual[Sha256::DigestBytes] = {};
    if (!Sha256::digest(image, bytes, actual) || !Sha256::equal(actual, trusted_digest))
        return Process::Capability::None;
    return Process::Capability::valid(granted) ? granted : Process::Capability::None;
}

}
#endif
