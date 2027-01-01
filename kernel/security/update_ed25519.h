#ifndef YUANXIANGOS_SECURITY_UPDATE_ED25519_H
#define YUANXIANGOS_SECURITY_UPDATE_ED25519_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::Security::Update {

// Ed25519 scalar order L in canonical little-endian representation.
// The upstream Dropbear verifier does not itself reject S >= L.
inline constexpr uint8_t ScalarOrder[32] = {
    0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,
    0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10
};

inline bool canonical_scalar(const uint8_t* scalar) {
    if (!scalar) return false;
    for (int i = 31; i >= 0; --i) {
        if (scalar[i] < ScalarOrder[i]) return true;
        if (scalar[i] > ScalarOrder[i]) return false;
    }
    return false;
}

// Encoded Edwards y-coordinate must be strictly less than 2^255-19.
// This is only an encoding check, not full curve or subgroup validation.
inline bool canonical_point_encoding(const uint8_t* point) {
    if (!point) return false;
    for (int i = 31; i >= 0; --i) {
        const uint8_t value = i == 31 ? point[i] & 0x7fu : point[i];
        const uint8_t limit = i == 31 ? 0x7fu : (i == 0 ? 0xedu : 0xffu);
        if (value < limit) return true;
        if (value > limit) return false;
    }
    return false;
}

inline bool canonical_signature(const uint8_t* signature, size_t length) {
    return signature && length == 64 && canonical_point_encoding(signature) &&
           canonical_scalar(signature + 32);
}

// Linked only with the independently staged, pinned upstream verifier.
extern "C" int yuanxiangos_update_ed25519_verify(const uint8_t* key,
                                             const uint8_t* message,
                                             unsigned long length,
                                             const uint8_t* signature);

inline bool verify_ed25519(const uint8_t* key, const uint8_t* message,
                           size_t length, const uint8_t* signature) {
    if (!key || !message || length != 80 || !canonical_point_encoding(key) ||
        !canonical_signature(signature, 64)) return false;
    return yuanxiangos_update_ed25519_verify(key, message, length, signature) == 1;
}

} // namespace YuanxiangOS::Security::Update
#endif
