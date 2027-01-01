#ifndef YUANXIANGOS_WEB_CONFIGURATION_H
#define YUANXIANGOS_WEB_CONFIGURATION_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::WebConfiguration {
constexpr uint32_t Version = 1;
constexpr uint32_t Port = 8443;
constexpr uint32_t CertificateCapacity = 2048;
constexpr uint32_t PrivateKeyCapacity = 512;
constexpr uint32_t PasswordIterations = 600000;

// Private, fixed-width configuration shared by the trusted provisioning
// path and its designated Ring3 consumer. No pointers or plaintext passwords.
// A valid configuration does not establish trusted UTC or deployment authority.
struct Configuration {
    uint32_t version;
    uint32_t port;
    uint32_t principal;
    uint32_t iterations;
    uint32_t certificate_bytes;
    uint32_t private_key_bytes;
    uint32_t reserved[2];
    uint8_t salt[32];
    uint8_t verifier[32];
    uint8_t certificate[CertificateCapacity];
    uint8_t private_key[PrivateKeyCapacity];
};
static_assert(sizeof(Configuration) == 2656, "Web configuration ABI");

inline void clear(Configuration& value) {
    volatile uint8_t* bytes = reinterpret_cast<volatile uint8_t*>(&value);
    for (size_t i = 0; i < sizeof(value); ++i) bytes[i] = 0;
}

inline bool nonzero(const uint8_t* bytes, size_t size) {
    uint8_t bits = 0;
    for (size_t i = 0; i < size; ++i) bits |= bytes[i];
    return bits != 0;
}

inline bool canonical_blob(const uint8_t* data, uint32_t size, uint32_t capacity) {
    if (!size || size > capacity || !nonzero(data, size)) return false;
    return !nonzero(data + size, capacity - size);
}

inline bool valid(const Configuration& value) {
    return value.version == Version && value.port == Port &&
           value.principal != 0 && value.iterations == PasswordIterations &&
           !value.reserved[0] && !value.reserved[1] &&
           nonzero(value.salt, sizeof(value.salt)) &&
           nonzero(value.verifier, sizeof(value.verifier)) &&
           canonical_blob(value.certificate, value.certificate_bytes, CertificateCapacity) &&
           canonical_blob(value.private_key, value.private_key_bytes, PrivateKeyCapacity);
}
}
#endif
