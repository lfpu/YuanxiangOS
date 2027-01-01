#include "../../kernel/services/update_write_authority.h"
#include <cassert>
#include <cstdio>

namespace U = YuanxiangOS::Services::Update;
namespace L = U::FixtureLayout;

static U::State writing(U::Slot active, uint64_t revision) {
    U::State state{};
    state.revision = revision;
    state.active = active;
    state.phase = U::Phase::Writing;
    state.confirmed.release = 41;
    state.candidate.release = 42;
    state.confirmed.digest[0] = 1;
    state.candidate.digest[0] = 2;
    return state;
}

int main() {
    U::WriteAuthority auth;
    assert(!auth.permits(1, L::DiskSectors, L::JournalFirst, 1));
    assert(!auth.bind(1, false));
    assert(!auth.bind(0, true));
    assert(auth.bind(1, true));
    assert(!auth.bind(2, true));
    assert(auth.permits(1, L::DiskSectors, L::JournalFirst, 1));
    assert(!auth.permits(1, L::DiskSectors, L::SlotAFirst, 1));
    assert(!auth.permits(1, L::DiskSectors, L::SlotBFirst, 1));
    std::puts("PASS 1: default deny and journal-only binding");

    auto state = writing(U::Slot::A, 2);
    assert(!auth.grant_candidate(2, state));
    auto wrong = state;
    wrong.phase = U::Phase::Pending;
    wrong.attempts = U::MaxTrialAttempts;
    assert(!auth.grant_candidate(1, wrong));
    assert(auth.grant_candidate(1, state));
    assert(auth.candidate_granted() && auth.revision() == 2);
    assert(!auth.grant_candidate(1, state));
    assert(!auth.permits(1, L::DiskSectors, L::SlotAFirst, 1));
    assert(auth.permits(1, L::DiskSectors, L::SlotBFirst, 8));
    assert(!auth.permits(1, L::DiskSectors, L::RecoveryFirst, 1));
    assert(!auth.permits(1, L::DiskSectors, L::SlotBFirst + L::SlotSectors - 1, 2));
    assert(!auth.permits(1, L::DiskSectors, L::SlotBFirst - 1, 2));
    assert(!auth.permits(2, L::DiskSectors, L::SlotBFirst, 1));
    assert(!auth.permits(1, L::DiskSectors - 1, L::SlotBFirst, 1));
    std::puts("PASS 2: candidate-only lease and active/recovery slot protection");

    auth.revoke_candidate();
    assert(!auth.candidate_granted());
    assert(!auth.permits(1, L::DiskSectors, L::SlotBFirst, 1));
    assert(!auth.grant_candidate(1, state));
    state = writing(U::Slot::B, 6);
    assert(auth.grant_candidate(1, state));
    assert(auth.permits(1, L::DiskSectors, L::SlotAFirst, 1));
    assert(!auth.permits(1, L::DiskSectors, L::SlotBFirst, 1));
    std::puts("PASS 3: revision replay denial and reversed A/B roles");

    auth.unbind();
    assert(!auth.current(1));
    assert(!auth.permits(1, L::DiskSectors, L::JournalFirst, 1));
    assert(!auth.grant_candidate(1, state));
    assert(auth.bind(2, true));
    assert(!auth.permits(1, L::DiskSectors, L::JournalFirst, 1));
    assert(!auth.permits(2, L::DiskSectors, L::SlotAFirst, 1));
    assert(auth.permits(2, L::DiskSectors, L::JournalFirst, 1));
    std::puts("PASS 4: detach and new media generation revoke slot access");
    std::puts("Update write authority: PASS 4/4");
}
