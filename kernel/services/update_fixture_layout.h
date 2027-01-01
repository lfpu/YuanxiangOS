#ifndef YUANXIANGOS_UPDATE_FIXTURE_LAYOUT_H
#define YUANXIANGOS_UPDATE_FIXTURE_LAYOUT_H

#include <stdint.h>

namespace YuanxiangOS::Services::Update::FixtureLayout {

// Separate disposable update disk format. Never accepted by the existing
// persistent-storage fixture or by production writable-storage policy.
constexpr uint64_t DiskSectors = 131072;
constexpr uint32_t SectorBytes = 512;
constexpr uint64_t SignatureSector = 2048;
constexpr uint64_t JournalFirst = 4096;
constexpr uint64_t JournalSectors = 32;
constexpr uint64_t SlotAFirst = 8192;
constexpr uint64_t SlotBFirst = 40960;
constexpr uint64_t SlotSectors = 32768;
constexpr uint64_t RecoveryFirst = 73728;
constexpr uint64_t RecoverySectors = 32768;
constexpr uint64_t SlotBytes = SlotSectors * SectorBytes;
constexpr uint32_t MaxTransferSectors = 8;

static_assert(JournalFirst + JournalSectors <= SlotAFirst);
static_assert(SlotAFirst + SlotSectors <= SlotBFirst);
static_assert(SlotBFirst + SlotSectors <= RecoveryFirst);
static_assert(RecoveryFirst + RecoverySectors <= DiskSectors);

constexpr uint8_t signature_byte(uint32_t offset) {
    constexpr char signature[] = "GRAPHOS-DISPOSABLE-UPDATE-FIXTURE-V1";
    return offset < sizeof(signature) - 1 ? static_cast<uint8_t>(signature[offset]) :
        static_cast<uint8_t>(offset * 61u + (offset >> 3u) * 23u + 0xb9u);
}

inline bool valid_signature(const uint8_t* data, uint32_t bytes) {
    if (!data || bytes != SectorBytes) return false;
    for (uint32_t i = 0; i < bytes; ++i)
        if (data[i] != signature_byte(i)) return false;
    return true;
}

constexpr bool within(uint64_t first, uint64_t length, uint64_t lba, uint32_t count) {
    return count && count <= MaxTransferSectors && lba >= first &&
           lba - first < length && uint64_t(count) <= length - (lba - first);
}

// Low-level fixture range. Recovery and all unallocated regions are immutable.
// A higher-level exclusive slot authority must additionally reject writes to
// the currently confirmed active slot. This function alone is not authorization.
constexpr bool writable_range(uint64_t capacity, uint64_t lba, uint32_t count) {
    return capacity == DiskSectors &&
           (within(JournalFirst, JournalSectors, lba, count) ||
            within(SlotAFirst, SlotSectors, lba, count) ||
            within(SlotBFirst, SlotSectors, lba, count));
}

constexpr bool authorized(bool fixture_build, bool explicit_request, bool read_only,
                          bool flush_supported, uint64_t capacity, bool signature_valid) {
    return fixture_build && explicit_request && !read_only && flush_supported &&
           capacity == DiskSectors && signature_valid;
}

}
#endif
