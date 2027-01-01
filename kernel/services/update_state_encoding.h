#ifndef YUANXIANGOS_UPDATE_STATE_ENCODING_H
#define YUANXIANGOS_UPDATE_STATE_ENCODING_H

#include "update_boot_policy.h"

namespace YuanxiangOS::Services::Update {

constexpr uint32_t StateBytes = 112;
constexpr uint8_t StateMagic[8] = {'G','R','U','P','S','T','A','1'};

// Canonical transaction payload, independent of compiler padding. The
// PersistentStore supplies crash-consistency and CRC, not authentication.
inline bool encode_state(const State& state, uint8_t* output, uint32_t size) {
    if (!output || size != StateBytes || !valid(state)) return false;
    for (unsigned i = 0; i < size; ++i) output[i] = 0;
    for (unsigned i = 0; i < sizeof(StateMagic); ++i) output[i] = StateMagic[i];
    Manifest::put32(output + 8, 1);
    output[12] = static_cast<uint8_t>(state.active);
    output[13] = static_cast<uint8_t>(state.phase);
    Manifest::put32(output + 16, state.attempts);
    Manifest::put64(output + 24, state.revision);
    Manifest::put64(output + 32, state.confirmed.release);
    Manifest::put64(output + 72, state.candidate.release);
    for (unsigned i = 0; i < 32; ++i) {
        output[40 + i] = state.confirmed.digest[i];
        output[80 + i] = state.candidate.digest[i];
    }
    return true;
}

inline bool decode_state(const uint8_t* input, uint32_t size, State& state) {
    state = {};
    if (!input || size != StateBytes) return false;
    for (unsigned i = 0; i < sizeof(StateMagic); ++i)
        if (input[i] != StateMagic[i]) return false;
    if (Manifest::get32(input + 8) != 1 || !Manifest::zero(input + 14, 2) ||
        !Manifest::zero(input + 20, 4)) return false;
    State candidate{};
    candidate.active = static_cast<Slot>(input[12]);
    candidate.phase = static_cast<Phase>(input[13]);
    candidate.attempts = Manifest::get32(input + 16);
    candidate.revision = Manifest::get64(input + 24);
    candidate.confirmed.release = Manifest::get64(input + 32);
    candidate.candidate.release = Manifest::get64(input + 72);
    for (unsigned i = 0; i < 32; ++i) {
        candidate.confirmed.digest[i] = input[40 + i];
        candidate.candidate.digest[i] = input[80 + i];
    }
    if (!valid(candidate)) return false;
    state = candidate;
    return true;
}

} // namespace YuanxiangOS::Services::Update
#endif
