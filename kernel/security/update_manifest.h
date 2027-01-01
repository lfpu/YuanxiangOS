#ifndef YUANXIANGOS_SECURITY_UPDATE_MANIFEST_H
#define YUANXIANGOS_SECURITY_UPDATE_MANIFEST_H

#include <stdint.h>
#include <stddef.h>
#include "sha256.h"

namespace YuanxiangOS::Security::Update {

constexpr uint32_t ManifestBytes = 80;
constexpr uint32_t SignatureBytes = 64;
constexpr uint32_t PublicKeyBytes = 32;
constexpr uint32_t EnvelopeBytes = ManifestBytes + SignatureBytes;
constexpr uint32_t FormatVersion = 1;
constexpr uint32_t ArchitectureAMD64 = 1;
constexpr uint64_t MaxImageBytes = 128ull * 1024 * 1024;
constexpr uint8_t Magic[8] = {'G','R','U','P','D','A','T','1'};

enum class Purpose : uint32_t { System = 1, Recovery = 2 };
enum class Result : uint8_t {
    Ok, InvalidArgument, InvalidManifest, WrongTarget, Replay,
    TooLarge, LengthMismatch, InvalidSignature, DigestMismatch, Unconfigured
};

struct Manifest {
    Purpose purpose;
    uint64_t release;
    uint64_t image_bytes;
    uint8_t digest[Sha256::DigestBytes];
};

// This callback is supplied only by a trusted, reviewed cryptographic backend.
// A missing backend or trust root must never permit an update.
using SignatureVerifier = bool (*)(const uint8_t* public_key,
                                   const uint8_t* message, size_t message_bytes,
                                   const uint8_t* signature);

inline uint32_t get32(const uint8_t* p) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t(p[i]) << (8u * i);
    return value;
}
inline uint64_t get64(const uint8_t* p) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= uint64_t(p[i]) << (8u * i);
    return value;
}
inline void put32(uint8_t* p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = uint8_t(value >> (8u * i));
}
inline void put64(uint8_t* p, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) p[i] = uint8_t(value >> (8u * i));
}
inline bool zero(const uint8_t* p, size_t size) {
    uint8_t any = 0;
    for (size_t i = 0; i < size; ++i) any |= p[i];
    return any == 0;
}
inline bool valid_purpose(Purpose value) {
    return value == Purpose::System || value == Purpose::Recovery;
}

// Canonical wire format: magic[8], format u32, architecture u32,
// purpose u32, reserved u32, release u64, image length u64,
// SHA256[32], reserved[8]. Signature covers all 80 bytes.
inline bool encode(const Manifest& manifest, uint8_t* output, size_t size) {
    if (!output || size != ManifestBytes || !valid_purpose(manifest.purpose) ||
        !manifest.release || !manifest.image_bytes || manifest.image_bytes > MaxImageBytes)
        return false;
    for (size_t i = 0; i < size; ++i) output[i] = 0;
    for (unsigned i = 0; i < sizeof(Magic); ++i) output[i] = Magic[i];
    put32(output + 8, FormatVersion);
    put32(output + 12, ArchitectureAMD64);
    put32(output + 16, static_cast<uint32_t>(manifest.purpose));
    put64(output + 24, manifest.release);
    put64(output + 32, manifest.image_bytes);
    for (unsigned i = 0; i < Sha256::DigestBytes; ++i) output[40 + i] = manifest.digest[i];
    return true;
}

inline Result decode(const uint8_t* input, size_t size, Manifest& output) {
    output = {};
    if (!input || size != ManifestBytes) return Result::InvalidArgument;
    for (unsigned i = 0; i < sizeof(Magic); ++i)
        if (input[i] != Magic[i]) return Result::InvalidManifest;
    if (get32(input + 8) != FormatVersion || !zero(input + 20, 4) || !zero(input + 72, 8))
        return Result::InvalidManifest;
    if (get32(input + 12) != ArchitectureAMD64) return Result::WrongTarget;
    Manifest candidate{};
    candidate.purpose = static_cast<Purpose>(get32(input + 16));
    candidate.release = get64(input + 24);
    candidate.image_bytes = get64(input + 32);
    if (!valid_purpose(candidate.purpose) || !candidate.release || !candidate.image_bytes)
        return Result::InvalidManifest;
    if (candidate.image_bytes > MaxImageBytes) return Result::TooLarge;
    for (unsigned i = 0; i < Sha256::DigestBytes; ++i) candidate.digest[i] = input[40 + i];
    output = candidate;
    return Result::Ok;
}

// Inputs must be immutable supervisor-owned snapshots for this call.
// Successful verification is not a disk-write or boot authorization.
inline Result verify(const uint8_t* envelope, size_t envelope_bytes,
                     const void* image, size_t image_bytes,
                     const uint8_t* trusted_key, size_t key_bytes,
                     SignatureVerifier verifier, Purpose expected_purpose,
                     uint64_t minimum_release, Manifest& output) {
    output = {};
    if (!envelope || envelope_bytes != EnvelopeBytes || !image || !image_bytes ||
        !valid_purpose(expected_purpose)) return Result::InvalidArgument;
    if (!verifier || !trusted_key || key_bytes != PublicKeyBytes || zero(trusted_key, PublicKeyBytes))
        return Result::Unconfigured;
    Manifest candidate{};
    const auto parsed = decode(envelope, ManifestBytes, candidate);
    if (parsed != Result::Ok) return parsed;
    if (candidate.purpose != expected_purpose) return Result::WrongTarget;
    if (candidate.release <= minimum_release) return Result::Replay;
    if (image_bytes != candidate.image_bytes) return Result::LengthMismatch;
    if (!verifier(trusted_key, envelope, ManifestBytes, envelope + ManifestBytes))
        return Result::InvalidSignature;
    uint8_t digest[Sha256::DigestBytes]{};
    if (!Sha256::digest(image, image_bytes, digest) || !Sha256::equal(digest, candidate.digest))
        return Result::DigestMismatch;
    output = candidate;
    return Result::Ok;
}

} // namespace YuanxiangOS::Security::Update
#endif
