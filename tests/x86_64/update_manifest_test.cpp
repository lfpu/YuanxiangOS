#include "../../kernel/security/update_manifest.h"
#include "../../kernel/security/update_ed25519.h"
#include "update_vectors.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace U = YuanxiangOS::Security::Update;
namespace V = UpdateVectors;
using U::Result;

int main() {
    uint8_t image[8193];
    for (unsigned i = 0; i < sizeof(image); ++i)
        image[i] = uint8_t(i * 73u + (i >> 3u) * 19u + 7u);
    uint8_t envelope[U::EnvelopeBytes];
    std::memcpy(envelope, V::ValidEnvelope, sizeof(envelope));
    U::Manifest output{};
    auto check = [&](const uint8_t* bytes, uint64_t floor = 41, U::Purpose purpose = U::Purpose::System, const uint8_t* key = V::TrustedKey) {
        return U::verify(bytes, U::EnvelopeBytes, image, sizeof(image), key,
                         U::PublicKeyBytes, U::verify_ed25519, purpose, floor, output);
    };
    assert(check(envelope) == Result::Ok);
    assert(output.release == 42 && output.image_bytes == sizeof(image));
    std::puts("[PASS] OpenSSL signed manifest accepted by independent upstream verifier");
    for (size_t i = 0; i < sizeof(envelope); ++i) {
        envelope[i] ^= 1;
        assert(check(envelope) != Result::Ok && output.release == 0);
        envelope[i] ^= 1;
    }
    std::puts("[PASS] All 144 single-byte manifest and signature mutations rejected");
    assert(check(envelope, 41, U::Purpose::System, V::ForeignKey) == Result::InvalidSignature);
    assert(check(V::ForeignEnvelope) == Result::InvalidSignature);
    assert(check(V::ForeignEnvelope, 41, U::Purpose::System, V::ForeignKey) == Result::Ok);
    std::puts("[PASS] Trust-root isolation and foreign signer rejection");
    image[4096] ^= 1;
    assert(check(envelope) == Result::DigestMismatch);
    image[4096] ^= 1;
    assert(U::verify(envelope, sizeof(envelope), image, sizeof(image)-1, V::TrustedKey, 32, U::verify_ed25519, U::Purpose::System, 41, output) == Result::LengthMismatch);
    std::puts("Image corruption and truncated image rejected: PASS");
    assert(check(envelope, 42) == Result::Replay);
    assert(check(envelope, 43) == Result::Replay);
    assert(check(envelope, UINT64_MAX) == Result::Replay);
    assert(check(V::ReplayEnvelope) == Result::Replay);
    std::puts("[PASS] Release floor, downgrade and replay rejection");
    assert(check(V::WrongArchitecture) == Result::WrongTarget);
    assert(check(V::ReservedEnvelope) == Result::InvalidManifest);
    assert(check(V::OversizedEnvelope) == Result::TooLarge);
    std::puts("[PASS] Correctly signed invalid manifests rejected");
    assert(check(V::RecoveryEnvelope) == Result::WrongTarget);
    assert(check(envelope, 41, U::Purpose::Recovery) == Result::WrongTarget);
    assert(check(V::RecoveryEnvelope, 41, U::Purpose::Recovery) == Result::Ok);
    std::puts("[PASS] System and recovery purpose separation");
    assert(check(V::NoncanonicalSignature) == Result::InvalidSignature);
    assert(!U::canonical_scalar(U::ScalarOrder));
    uint8_t excessive[32];
    std::memset(excessive, 255, sizeof(excessive));
    assert(!U::canonical_scalar(excessive));
    assert(!U::canonical_point_encoding(excessive));
    std::puts("[PASS] Noncanonical scalar and point encodings rejected");
    uint8_t weak_key[32] = {1};
    uint8_t forged[64] = {1};
    assert(!U::verify_ed25519(weak_key, envelope, 80, forged));
    std::memset(weak_key, 0, sizeof(weak_key));
    assert(!U::verify_ed25519(weak_key, envelope, 80, forged));
    weak_key[0] = 1;
    weak_key[31] = 0x80;
    assert(!U::verify_ed25519(weak_key, envelope, 80, forged));
    assert(!U::verify_ed25519(V::TrustedKey, envelope, 80, forged));
    std::puts("[PASS] Identity, low-order, negative-zero and forged signature rejected");
    uint8_t missing[32]{};
    assert(check(envelope, 41, U::Purpose::System, missing) == Result::Unconfigured);
    assert(U::verify(envelope, sizeof(envelope), image, sizeof(image), V::TrustedKey,
                     32, nullptr, U::Purpose::System, 41, output) == Result::Unconfigured);
    assert(U::verify(envelope, sizeof(envelope)-1, image, sizeof(image), V::TrustedKey,
                     32, U::verify_ed25519, U::Purpose::System, 41, output) == Result::InvalidArgument);
    assert(output.release == 0);
    std::puts("[PASS] Missing trust root, backend and malformed envelope fail closed");
    std::puts("Update manifest policy: PASS 10/10");
}
