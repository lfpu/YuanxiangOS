#include "../../kernel/platform/ap_trampoline_claim.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    static_assert(!std::is_copy_constructible<TrampolineClaim>::value);
    static_assert(!std::is_copy_assignable<TrampolineClaim>::value);
    static_assert(!std::is_move_constructible<TrampolineClaim>::value);
    MultibootMemoryMapEntry map[] = {
        {20, 0, 0x9f000, 1},
        {20, 0x12000, 4096, 2}
    };
    ExcludedRange exclusion{0x14000, 4096};
    MemoryView view{reinterpret_cast<const uint8_t*>(map), sizeof(map), &exclusion, 1, 0x9f000, 0x9e000};
    {
        TrampolineClaim claim;
        assert(claim.state() == ClaimState::Empty);
        assert(!claim.publish());
        assert(!claim.claim(view, 0x13000, false));
        assert(!claim.claim(view, 0x12000, true));
        assert(!claim.claim(view, 0x14000, true));
        assert(!claim.claim(view, 0x13001, true));
        assert(claim.address() == 0 && claim.vector() == 0);
        assert(claim.claim(view, 0x13000, true));
        assert(claim.state() == ClaimState::Claimed);
        assert(claim.address() == 0x13000 && claim.vector() == 0x13);
        assert(!claim.claim(view, 0x15000, true));
        assert(claim.release_unpublished());
        assert(claim.state() == ClaimState::Empty);
        assert(claim.address() == 0 && claim.vector() == 0);
        assert(claim.release_unpublished());
        assert(claim.claim(view, 0x15000, true));
    }
    std::puts("[PASS] Explicit ownership prerequisite, invalid candidate rejection and unpublished release");
    {
        TrampolineClaim claim;
        assert(claim.claim(view, 0x13000, true));
        assert(claim.publish());
        assert(claim.state() == ClaimState::Published);
        assert(!claim.publish());
        assert(!claim.release_unpublished());
        assert(!claim.claim(view, 0x15000, true));
        claim.quarantine();
        assert(claim.state() == ClaimState::Quarantined);
        assert(!claim.release_unpublished());
        assert(!claim.publish());
        assert(claim.address() == 0x13000 && claim.vector() == 0x13);
    }
    std::puts("[PASS] Published trampoline address retained after unconfirmed AP startup");
    {
        TrampolineClaim claim;
        assert(claim.claim(view, 0x13000, true));
        claim.quarantine();
        assert(!claim.release_unpublished());
        assert(!claim.publish());
        assert(claim.address() == 0x13000);
    }
    std::puts("[PASS] Quarantine is irreversible within the current boot");
    return 0;
}
