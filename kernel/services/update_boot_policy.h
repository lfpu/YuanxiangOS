#ifndef YUANXIANGOS_UPDATE_BOOT_POLICY_H
#define YUANXIANGOS_UPDATE_BOOT_POLICY_H

#include <stdint.h>
#include "../security/update_manifest.h"

namespace YuanxiangOS::Services::Update {

namespace Manifest = Security::Update;
constexpr uint32_t MaxTrialAttempts = 2;

enum class Slot : uint8_t { A = 0, B = 1, None = 2 };
enum class Phase : uint8_t { Confirmed = 0, Writing = 1, Pending = 2, Trial = 3 };
enum class BootTarget : uint8_t { Halt, Confirmed, Candidate, Recovery };
enum class Status : uint8_t { Ok, InvalidState, InvalidArgument, Denied, Replay, Exhausted, CommitFailed };

struct ImageIdentity {
    uint64_t release;
    uint8_t digest[32];
};

struct State {
    uint64_t revision;
    Slot active;
    Phase phase;
    uint32_t attempts;
    ImageIdentity confirmed;
    ImageIdentity candidate;
};

struct BootDecision {
    BootTarget target;
    Slot slot;
    uint64_t revision;
    ImageIdentity identity;
};

inline bool valid_slot(Slot slot) { return slot == Slot::A || slot == Slot::B; }
inline Slot inactive(Slot slot) {
    return slot == Slot::A ? Slot::B : slot == Slot::B ? Slot::A : Slot::None;
}
inline bool valid_identity(const ImageIdentity& id) {
    return id.release && !Manifest::zero(id.digest, sizeof(id.digest));
}
inline bool empty_identity(const ImageIdentity& id) {
    return !id.release && Manifest::zero(id.digest, sizeof(id.digest));
}
inline bool same_identity(const ImageIdentity& a, const ImageIdentity& b) {
    return a.release == b.release && Security::Sha256::equal(a.digest, b.digest);
}
inline bool valid(const State& state) {
    if (!state.revision || !valid_slot(state.active) || !valid_identity(state.confirmed)) return false;
    if (state.phase == Phase::Confirmed)
        return !state.attempts && empty_identity(state.candidate);
    if (!valid_identity(state.candidate) || state.candidate.release <= state.confirmed.release)
        return false;
    switch (state.phase) {
        case Phase::Writing: return state.attempts == 0;
        case Phase::Pending: return state.attempts == MaxTrialAttempts;
        case Phase::Trial: return state.attempts < MaxTrialAttempts;
        default: return false;
    }
}

inline ImageIdentity identity(const Manifest::Manifest& manifest) {
    ImageIdentity result{};
    result.release = manifest.release;
    for (unsigned i = 0; i < 32; ++i) result.digest[i] = manifest.digest[i];
    return result;
}

// Trusted serialized supervisor only. This pure transition layer performs
// no I/O. The service must persist a proposed state before acting on it.
// A verified Manifest is supplied by the supervisor, never trusted from Ring3.
inline Status begin_update(const State& state, const Manifest::Manifest& verified,
                           Slot target, State& next) {
    next = {};
    if (!valid(state) || state.phase != Phase::Confirmed) return Status::InvalidState;
    if (target != inactive(state.active)) return Status::Denied;
    if (verified.purpose != Manifest::Purpose::System || !verified.image_bytes ||
        verified.image_bytes > Manifest::MaxImageBytes || !valid_identity(identity(verified)))
        return Status::InvalidArgument;
    if (verified.release <= state.confirmed.release) return Status::Replay;
    if (state.revision == UINT64_MAX) return Status::Exhausted;
    next = state;
    ++next.revision;
    next.phase = Phase::Writing;
    next.candidate = identity(verified);
    return Status::Ok;
}

// Must receive identity from a complete read-back verification after Flush.
inline Status finish_write(const State& state, Slot slot,
                           const ImageIdentity& observed, State& next) {
    next = {};
    if (!valid(state) || state.phase != Phase::Writing) return Status::InvalidState;
    if (slot != inactive(state.active) || !same_identity(observed, state.candidate))
        return Status::Denied;
    if (state.revision == UINT64_MAX) return Status::Exhausted;
    next = state;
    ++next.revision;
    next.phase = Phase::Pending;
    next.attempts = MaxTrialAttempts;
    return Status::Ok;
}

inline Status abandon(const State& state, State& next) {
    next = {};
    if (!valid(state) || state.phase == Phase::Confirmed) return Status::InvalidState;
    if (state.revision == UINT64_MAX) return Status::Exhausted;
    next = state;
    ++next.revision;
    next.phase = Phase::Confirmed;
    next.attempts = 0;
    next.candidate = {};
    return Status::Ok;
}

// Persist consumption before transferring control. A reboot without a
// successful confirmation cannot recover the already consumed attempt.
inline Status consume_attempt(const State& state, const ImageIdentity& verified,
                              State& next) {
    next = {};
    if (!valid(state) || (state.phase != Phase::Pending && state.phase != Phase::Trial))
        return Status::InvalidState;
    if (!state.attempts || state.revision == UINT64_MAX) return Status::Exhausted;
    if (!same_identity(verified, state.candidate)) return Status::Denied;
    next = state;
    ++next.revision;
    next.phase = Phase::Trial;
    --next.attempts;
    return Status::Ok;
}

// Boot revision and observed identity must be obtained from the trusted
// current boot context, not from an application-supplied version number.
inline Status confirm(const State& state, Slot running, uint64_t boot_revision,
                      const ImageIdentity& observed, bool healthy, State& next) {
    next = {};
    if (!valid(state) || state.phase != Phase::Trial) return Status::InvalidState;
    if (!healthy || running != inactive(state.active) || boot_revision != state.revision ||
        !same_identity(observed, state.candidate)) return Status::Denied;
    if (state.revision == UINT64_MAX) return Status::Exhausted;
    next = state;
    ++next.revision;
    next.active = running;
    next.confirmed = state.candidate;
    next.candidate = {};
    next.phase = Phase::Confirmed;
    next.attempts = 0;
    return Status::Ok;
}

// Selection after independently verifying the actual confirmed image.
// Recovery is a separate signed purpose and cannot confirm a system update.
inline BootDecision fallback(const State& state, const ImageIdentity& confirmed,
                             const Manifest::Manifest* recovery) {
    if (!valid(state)) return {};
    if (same_identity(state.confirmed, confirmed))
        return {BootTarget::Confirmed, state.active, state.revision, confirmed};
    if (recovery && recovery->purpose == Manifest::Purpose::Recovery &&
        recovery->release >= state.confirmed.release && recovery->image_bytes &&
        recovery->image_bytes <= Manifest::MaxImageBytes && valid_identity(identity(*recovery)))
        return {BootTarget::Recovery, Slot::None, state.revision, identity(*recovery)};
    return {};
}

} // namespace YuanxiangOS::Services::Update
#endif
