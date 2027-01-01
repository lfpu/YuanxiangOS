#include "../../kernel/services/update_fixture_layout.h"
#include "../../kernel/storage/block_write_policy.h"
#include <cassert>
#include <cstdio>

namespace U = YuanxiangOS::Services::Update::FixtureLayout;
namespace W = YuanxiangOS::Storage::WritePolicy;

int main() {
    uint8_t signature[U::SectorBytes]{};
    for (unsigned i = 0; i < sizeof(signature); ++i) signature[i] = U::signature_byte(i);
    assert(U::valid_signature(signature, sizeof(signature)));
    assert(!W::valid_signature(signature, sizeof(signature)));
    for (unsigned i = 0; i < sizeof(signature); ++i) {
        signature[i] ^= 1;
        assert(!U::valid_signature(signature, sizeof(signature)));
        signature[i] ^= 1;
    }
    for (unsigned i = 0; i < sizeof(signature); ++i) signature[i] = W::signature_byte(i);
    assert(!U::valid_signature(signature, sizeof(signature)));
    std::puts("PASS 1: independent media signature and all 512 mutations");

    assert(U::writable_range(U::DiskSectors, U::JournalFirst, 8));
    assert(U::writable_range(U::DiskSectors, U::SlotAFirst, 8));
    assert(U::writable_range(U::DiskSectors, U::SlotBFirst, 8));
    assert(!U::writable_range(U::DiskSectors, 0, 1));
    assert(!U::writable_range(U::DiskSectors, U::SignatureSector, 1));
    assert(!U::writable_range(U::DiskSectors, U::RecoveryFirst, 1));
    assert(!U::writable_range(U::DiskSectors, U::SlotAFirst-1, 2));
    assert(!U::writable_range(U::DiskSectors, U::SlotAFirst+U::SlotSectors-1, 2));
    assert(!U::writable_range(U::DiskSectors, U::SlotBFirst+U::SlotSectors-1, 2));
    assert(!U::writable_range(U::DiskSectors, U::JournalFirst+U::JournalSectors-1, 2));
    assert(!U::writable_range(U::DiskSectors, UINT64_MAX, 8));
    assert(!U::writable_range(U::DiskSectors, U::SlotBFirst, 0));
    assert(!U::writable_range(U::DiskSectors, U::SlotBFirst, 9));
    assert(!U::writable_range(W::FixtureSectors, U::SlotAFirst, 1));
    assert(!W::permits(U::DiskSectors, U::JournalFirst, 1));
    std::puts("PASS 2: disjoint write regions, recovery protection and overflow bounds");

    unsigned accepted = 0;
    for (unsigned mask = 0; mask < 32; ++mask) {
        const bool fixture = mask & 1;
        const bool requested = mask & 2;
        const bool readonly = mask & 4;
        const bool flush = mask & 8;
        const bool signed_media = mask & 16;
        const bool allowed = U::authorized(fixture, requested, readonly, flush, U::DiskSectors, signed_media);
        assert(allowed == (fixture && requested && !readonly && flush && signed_media));
        if (allowed) ++accepted;
    }
    assert(accepted == 1);
    assert(!U::authorized(true, true, false, true, W::FixtureSectors, true));
    std::puts("PASS 3: exhaustive fixture authorization combinations");
    std::puts("Update fixture layout: PASS 3/3");
}
