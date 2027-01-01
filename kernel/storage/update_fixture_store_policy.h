#ifndef YUANXIANGOS_UPDATE_FIXTURE_STORE_POLICY_H
#define YUANXIANGOS_UPDATE_FIXTURE_STORE_POLICY_H

#include "block_write_policy.h"
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#include "../services/update_fixture_layout.h"
#endif

namespace YuanxiangOS::Storage::Persistent::RegionPolicy {

// Preserve the existing 4MiB fixture in all other configurations.
// A dedicated update build accepts only its independent 64MiB media.
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
namespace L = Services::Update::FixtureLayout;
constexpr uint64_t Capacity = L::DiskSectors;
constexpr uint64_t First = L::JournalFirst;
constexpr uint64_t Sectors = L::JournalSectors;
constexpr uint64_t SignatureSector = L::SignatureSector;
constexpr uint32_t SectorBytes = L::SectorBytes;
inline bool valid_signature(const uint8_t* data, uint32_t bytes) {
    return L::valid_signature(data, bytes);
}
constexpr bool permits(uint64_t capacity, uint64_t lba, uint32_t count) {
    return capacity == Capacity && L::within(First, Sectors, lba, count);
}
#else
constexpr uint64_t Capacity = WritePolicy::FixtureSectors;
constexpr uint64_t First = WritePolicy::FirstWritableSector;
constexpr uint64_t Sectors = WritePolicy::WritableSectors;
constexpr uint64_t SignatureSector = WritePolicy::SignatureSector;
constexpr uint32_t SectorBytes = WritePolicy::SectorBytes;
inline bool valid_signature(const uint8_t* data, uint32_t bytes) {
    return WritePolicy::valid_signature(data, bytes);
}
constexpr bool permits(uint64_t capacity, uint64_t lba, uint32_t count) {
    return WritePolicy::permits(capacity, lba, count);
}
#endif

}
#endif
