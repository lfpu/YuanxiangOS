#include "update_fixture.h"
#include "../security/update_manifest.h"
#include "../security/update_ed25519.h"
#include "../services/update_state_encoding.h"
#include "../port.h"
#include "update_vectors.h"

#if !defined(YUANXIANGOS_UPDATE_FIXTURE)
#error Update fixture must never enter normal kernel builds
#endif

namespace YuanxiangOS::Runtime::UpdateFixture {
namespace {
namespace M = Security::Update;
namespace U = Services::Update;
namespace V = UpdateVectors;
uint8_t image[8193];
uint8_t envelope[M::EnvelopeBytes];
uint8_t state_wire[U::StateBytes];

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

M::Result verify(const uint8_t* bytes, M::Manifest& parsed,
                 M::Purpose purpose = M::Purpose::System,
                 uint64_t floor = 41, const uint8_t* key = V::TrustedKey) {
    return M::verify(bytes, M::EnvelopeBytes, image, sizeof(image), key,
                     M::PublicKeyBytes, M::verify_ed25519, purpose, floor, parsed);
}

bool test() {
    for (unsigned i = 0; i < sizeof(image); ++i)
        image[i] = uint8_t(i * 73u + (i >> 3u) * 19u + 7u);
    M::Manifest parsed{};
    if (verify(V::ValidEnvelope, parsed) != M::Result::Ok || parsed.release != 42)
        return false;
    const auto candidate = parsed;
    log("[UPDATE-FIXTURE] RING0 ED25519 SHA256 PASS\r\n");
    if (verify(V::ForeignEnvelope, parsed) != M::Result::InvalidSignature ||
        verify(V::NoncanonicalSignature, parsed) != M::Result::InvalidSignature ||
        verify(V::ReplayEnvelope, parsed) != M::Result::Replay ||
        verify(V::WrongArchitecture, parsed) != M::Result::WrongTarget ||
        verify(V::ReservedEnvelope, parsed) != M::Result::InvalidManifest ||
        verify(V::OversizedEnvelope, parsed) != M::Result::TooLarge ||
        verify(V::RecoveryEnvelope, parsed) != M::Result::WrongTarget ||
        verify(V::ValidEnvelope, parsed, M::Purpose::System, 41, V::ForeignKey) != M::Result::InvalidSignature)
        return false;
    for (unsigned i = 0; i < sizeof(envelope); ++i) envelope[i] = V::ValidEnvelope[i];
    for (unsigned i = 0; i < sizeof(envelope); ++i) {
        envelope[i] ^= 1;
        if (verify(envelope, parsed) == M::Result::Ok || parsed.release) return false;
        envelope[i] ^= 1;
    }
    image[4096] ^= 1;
    if (verify(V::ValidEnvelope, parsed) != M::Result::DigestMismatch) return false;
    image[4096] ^= 1;
    log("[UPDATE-FIXTURE] RING0 SIGNATURE TAMPER REPLAY DENIED PASS\r\n");
    if (verify(V::RecoveryEnvelope, parsed, M::Purpose::Recovery) != M::Result::Ok)
        return false;
    const auto recovery = parsed;
    auto previous = U::identity(candidate);
    previous.release = 41;
    previous.digest[0] ^= 1;
    const U::State initial{1, U::Slot::A, U::Phase::Confirmed, 0, previous, {}};
    U::State writing{}, pending{}, trial{}, exhausted{}, decoded{}, next{};
    if (U::begin_update(initial, candidate, U::Slot::A, next) != U::Status::Denied ||
        U::begin_update(initial, candidate, U::Slot::B, writing) != U::Status::Ok ||
        U::finish_write(writing, U::Slot::B, U::identity(candidate), pending) != U::Status::Ok ||
        U::consume_attempt(pending, pending.candidate, trial) != U::Status::Ok ||
        U::consume_attempt(trial, trial.candidate, exhausted) != U::Status::Ok ||
        U::consume_attempt(exhausted, exhausted.candidate, next) != U::Status::Exhausted ||
        U::confirm(exhausted, U::Slot::B, trial.revision, exhausted.candidate, true, next) != U::Status::Denied ||
        !U::encode_state(exhausted, state_wire, sizeof(state_wire)) ||
        !U::decode_state(state_wire, sizeof(state_wire), decoded) || decoded.attempts != 0)
        return false;
    if (U::fallback(decoded, previous, nullptr).target != U::BootTarget::Confirmed ||
        U::fallback(decoded, {}, &candidate).target != U::BootTarget::Halt ||
        U::fallback(decoded, {}, &recovery).target != U::BootTarget::Recovery)
        return false;
    log("[UPDATE-FIXTURE] RING0 BOOT POLICY SIMULATION PASS\r\n");
    return true;
}
}

void run() {
    log("[UPDATE-FIXTURE] START NO DISK WRITES\r\n");
    log(test() ? "[UPDATE-FIXTURE] PASS\r\n" : "[UPDATE-FIXTURE] FAIL\r\n");
}
}
