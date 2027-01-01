#include "../../kernel/storage/block_write_policy.h"
#include <cassert>
#include <cstdio>

namespace W = YuanxiangOS::Storage::WritePolicy;

int main() {
    assert(!W::requested(nullptr));
    assert(!W::requested(""));
    assert(!W::requested("yuanxiangos.runtime_probe=1"));
    assert(W::requested("yuanxiangos.block_write=fixture"));
    assert(W::requested("yuanxiangos.mode=headless yuanxiangos.block_write=fixture yuanxiangos.runtime_probe=1"));
    assert(!W::requested("yuanxiangos.block_write"));
    assert(!W::requested("yuanxiangos.block_write=1"));
    assert(!W::requested("yuanxiangos.block_write=fixture-extra"));
    assert(!W::requested("yuanxiangos.block_write=fixture yuanxiangos.block_write=fixture"));
    assert(!W::requested("yuanxiangos.block_write=fixture yuanxiangos.block_write=off"));
    assert(!W::requested("yuanxiangos.block_write=off yuanxiangos.block_write=fixture"));
    assert(!W::requested("yuanxiangos.block_write_other=fixture"));
    assert(!W::requested("xyuanxiangos.block_write=fixture"));

    uint8_t signature[W::SectorBytes]{};
    for (uint32_t i = 0; i < sizeof(signature); ++i)
        signature[i] = W::signature_byte(i);
    assert(W::valid_signature(signature, sizeof(signature)));
    assert(!W::valid_signature(nullptr, sizeof(signature)));
    assert(!W::valid_signature(signature, sizeof(signature) - 1));
    for (uint32_t i = 0; i < sizeof(signature); ++i) {
        signature[i] ^= 1;
        assert(!W::valid_signature(signature, sizeof(signature)));
        signature[i] ^= 1;
    }

    // Every authorization prerequisite must be satisfied independently.
    for (uint32_t mask = 0; mask < 64; ++mask) {
        const bool fixture = mask & 1;
        const bool request = mask & 2;
        const bool writable = mask & 4;
        const bool flush = mask & 8;
        const bool geometry = mask & 16;
        const bool signed_media = mask & 32;
        assert(W::authorized(fixture, request, !writable, flush,
            geometry ? W::FixtureSectors : W::FixtureSectors + 1,
            signed_media) == (mask == 63));
    }

    // Exhaustively verify every sector and request length near the boundary.
    for (uint64_t lba = 0; lba <= W::FixtureSectors; ++lba) {
        for (uint32_t count = 0; count <= 9; ++count) {
            const bool expected = count > 0 && count <= W::MaxRequestSectors &&
                lba >= W::FirstWritableSector &&
                lba + count <= W::FirstWritableSector + W::WritableSectors;
            assert(W::permits(W::FixtureSectors, lba, count) == expected);
        }
    }
    assert(!W::permits(W::FixtureSectors, UINT64_MAX, 1));
    assert(!W::permits(W::FixtureSectors, UINT64_MAX - 3, 8));
    assert(!W::permits(W::FixtureSectors, W::SignatureSector, 1));
    assert(!W::permits(W::FixtureSectors + 1, W::FirstWritableSector, 1));
    assert(!W::permits(W::FixtureSectors, W::FirstWritableSector, UINT32_MAX));
    std::puts("[PASS] Block write authorization, signature integrity and restricted LBA policy");
    return 0;
}
