#include "../../kernel/services/update_state_encoding.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace U = YuanxiangOS::Services::Update;
namespace M = YuanxiangOS::Security::Update;
using U::Status;

static M::Manifest manifest(uint64_t release, M::Purpose purpose = M::Purpose::System) {
    M::Manifest result{};
    result.release = release;
    result.purpose = purpose;
    result.image_bytes = 4096;
    for (unsigned i = 0; i < 32; ++i) result.digest[i] = uint8_t(release + i);
    return result;
}

int main() {
    const auto old_image = manifest(41);
    const auto new_image = manifest(42);
    const auto recovery = manifest(43, M::Purpose::Recovery);
    const U::State initial{1, U::Slot::A, U::Phase::Confirmed, 0, U::identity(old_image), {}};
    U::State writing{}, pending{}, trial{}, next{};
    assert(U::valid(initial));
    assert(U::begin_update(initial, new_image, U::Slot::A, next) == Status::Denied);
    assert(U::begin_update(initial, old_image, U::Slot::B, next) == Status::Replay);
    assert(U::begin_update(initial, recovery, U::Slot::B, next) == Status::InvalidArgument);
    assert(U::begin_update(initial, new_image, U::Slot::B, writing) == Status::Ok);
    assert(writing.revision == 2 && writing.active == U::Slot::A);
    assert(U::same_identity(writing.confirmed, initial.confirmed));
    std::puts("PASS 1: inactive target and monotonic release policy");

    assert(U::finish_write(writing, U::Slot::B, initial.confirmed, next) == Status::Denied);
    assert(U::finish_write(writing, U::Slot::A, writing.candidate, next) == Status::Denied);
    assert(U::consume_attempt(writing, writing.candidate, next) == Status::InvalidState);
    assert(U::finish_write(writing, U::Slot::B, writing.candidate, pending) == Status::Ok);
    assert(pending.attempts == 2 && pending.revision == 3);
    std::puts("PASS 2: verified read-back required before pending state");

    assert(U::consume_attempt(pending, initial.confirmed, next) == Status::Denied);
    assert(U::consume_attempt(pending, pending.candidate, trial) == Status::Ok);
    assert(trial.revision == 4 && trial.attempts == 1);
    assert(U::consume_attempt(trial, trial.candidate, next) == Status::Ok);
    const auto exhausted = next;
    assert(exhausted.attempts == 0 && exhausted.revision == 5);
    assert(U::consume_attempt(exhausted, exhausted.candidate, next) == Status::Exhausted);
    std::puts("PASS 3: bounded trial attempts and revision tracking");

    assert(U::confirm(trial, U::Slot::A, trial.revision, trial.candidate, true, next) == Status::Denied);
    assert(U::confirm(trial, U::Slot::B, pending.revision, trial.candidate, true, next) == Status::Denied);
    assert(U::confirm(trial, U::Slot::B, trial.revision, initial.confirmed, true, next) == Status::Denied);
    assert(U::confirm(trial, U::Slot::B, trial.revision, trial.candidate, false, next) == Status::Denied);
    assert(U::confirm(exhausted, U::Slot::B, exhausted.revision, exhausted.candidate, true, next) == Status::Ok);
    const auto confirmed = next;
    assert(confirmed.active == U::Slot::B && confirmed.confirmed.release == 42);
    assert(U::begin_update(confirmed, old_image, U::Slot::A, next) == Status::Replay);
    assert(U::begin_update(confirmed, new_image, U::Slot::A, next) == Status::Replay);
    std::puts("PASS 4: current boot identity, revision and health confirmation");

    for (const auto& state : {writing, pending, trial, exhausted}) {
        assert(U::abandon(state, next) == Status::Ok);
        assert(next.active == initial.active && U::same_identity(next.confirmed, initial.confirmed));
        assert(U::empty_identity(next.candidate) && next.phase == U::Phase::Confirmed);
    }
    std::puts("PASS 5: interrupted update retains confirmed slot");

    assert(U::fallback(exhausted, initial.confirmed, nullptr).target == U::BootTarget::Confirmed);
    assert(U::fallback(exhausted, {}, nullptr).target == U::BootTarget::Halt);
    assert(U::fallback(exhausted, {}, &new_image).target == U::BootTarget::Halt);
    assert(U::fallback(exhausted, {}, &recovery).target == U::BootTarget::Recovery);
    const auto obsolete = manifest(40, M::Purpose::Recovery);
    assert(U::fallback(exhausted, {}, &obsolete).target == U::BootTarget::Halt);
    std::puts("PASS 6: confirmed fallback and separate recovery purpose");

    uint8_t wire[U::StateBytes]{};
    U::State decoded{};
    for (const auto& state : {initial, writing, pending, trial, exhausted, confirmed}) {
        assert(U::encode_state(state, wire, sizeof(wire)));
        assert(U::decode_state(wire, sizeof(wire), decoded));
        uint8_t roundtrip[U::StateBytes]{};
        assert(U::encode_state(decoded, roundtrip, sizeof(roundtrip)));
        assert(std::memcmp(wire, roundtrip, sizeof(wire)) == 0);
    }
    assert(U::encode_state(initial, wire, sizeof(wire)));
    wire[14] = 1;
    assert(!U::decode_state(wire, sizeof(wire), decoded));
    wire[14] = 0;
    wire[12] = 255;
    assert(!U::decode_state(wire, sizeof(wire), decoded));
    wire[12] = 0;
    wire[13] = 255;
    assert(!U::decode_state(wire, sizeof(wire), decoded));
    assert(!U::decode_state(wire, sizeof(wire)-1, decoded));
    std::puts("PASS 7: canonical encoding and malformed state rejection");

    auto overflow = initial;
    overflow.revision = UINT64_MAX;
    assert(U::begin_update(overflow, new_image, U::Slot::B, next) == Status::Exhausted);
    auto invalid = pending;
    invalid.attempts = 3;
    assert(!U::valid(invalid));
    assert(U::consume_attempt(invalid, invalid.candidate, next) == Status::InvalidState);
    std::puts("PASS 8: revision overflow and corrupt attempt counter rejection");
    std::puts("Update boot policy: PASS 8/8 (pure transition tests)");
}
