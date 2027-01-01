#ifndef YUANXIANGOS_WEB_CREDENTIAL_H
#define YUANXIANGOS_WEB_CREDENTIAL_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::Web {

// Explicitly provisioned verifier. Never contains a plaintext password.
// A principal identifier identifies a user, not a kernel capability mask.
struct Credential {
    static constexpr uint32_t Version = 1;
    static constexpr size_t SaltBytes = 32;
    static constexpr size_t DigestBytes = 32;
    static constexpr size_t MaxPasswordBytes = 128;
    static constexpr uint32_t Iterations = 600000;

    uint32_t version = 0;
    uint32_t principal = 0;
    uint32_t iterations = 0;
    uint8_t salt[SaltBytes]{};
    uint8_t verifier[DigestBytes]{};
};

inline bool nonzero(const uint8_t* bytes, size_t size) {
    uint8_t bits = 0;
    for (size_t i = 0; i < size; ++i) bits |= bytes[i];
    return bits != 0;
}

inline bool valid_credential(const Credential& credential) {
    return credential.version == Credential::Version &&
           credential.principal != 0 &&
           credential.iterations == Credential::Iterations &&
           nonzero(credential.salt, Credential::SaltBytes) &&
           nonzero(credential.verifier, Credential::DigestBytes);
}

inline void secure_clear(void* buffer, size_t bytes) {
    auto* p = static_cast<volatile uint8_t*>(buffer);
    for (size_t i = 0; i < bytes; ++i) p[i] = 0;
}

// Implemented using the original wolfCrypt PBKDF2-HMAC-SHA256 primitive.
// No fallback verifier, default password or reduced iteration count.
bool verify_password(const Credential& credential,
                     const uint8_t* password, size_t bytes);

}
#endif
