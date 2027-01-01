#ifndef YUANXIANGOS_PERSISTENT_LAYOUT_H
#define YUANXIANGOS_PERSISTENT_LAYOUT_H

#include <stdint.h>
#include "partition_encoding.h"

namespace YuanxiangOS::Storage::Persistent {

constexpr uint32_t SectorSize = 512;
constexpr uint32_t SlotSectors = 16;
constexpr uint32_t SlotCount = 2;
constexpr uint32_t RegionSectors = SlotCount * SlotSectors;
constexpr uint32_t PayloadSectors = SlotSectors - 1;
constexpr uint32_t MaxPayloadBytes = PayloadSectors * SectorSize;
constexpr uint32_t FormatVersion = 1;
constexpr uint32_t HeaderCrcOffset = 28;
constexpr uint8_t Magic[8] = {'G','R','P','S','T','O','R','1'};
namespace E = PartitionEncoding;

struct Commit {
    uint64_t sequence;
    uint32_t length;
    uint32_t payload_crc;
};

inline void put32(uint8_t* output, uint32_t value) {
    for (uint32_t i = 0; i < 4; ++i)
        output[i] = static_cast<uint8_t>(value >> (i * 8u));
}

inline void put64(uint8_t* output, uint64_t value) {
    for (uint32_t i = 0; i < 8; ++i)
        output[i] = static_cast<uint8_t>(value >> (i * 8u));
}

inline uint32_t crc32(const uint8_t* data, uint32_t length) {
    E::Crc32 crc;
    crc.update(data, length);
    return crc.value();
}

inline bool blank(const uint8_t* sector) {
    if (!sector) return false;
    for (uint32_t i = 0; i < SectorSize; ++i)
        if (sector[i]) return false;
    return true;
}

inline uint32_t header_crc(const uint8_t* sector) {
    E::Crc32 crc;
    constexpr uint8_t zero[4]{};
    crc.update(sector, HeaderCrcOffset);
    crc.update(zero, sizeof(zero));
    crc.update(sector + HeaderCrcOffset + 4, SectorSize - HeaderCrcOffset - 4);
    return crc.value();
}

inline bool encode_commit(uint8_t* sector, const Commit& commit) {
    if (!sector || !commit.sequence || commit.length > MaxPayloadBytes) return false;
    for (uint32_t i = 0; i < SectorSize; ++i) sector[i] = 0;
    for (uint32_t i = 0; i < sizeof(Magic); ++i) sector[i] = Magic[i];
    put32(sector + 8, FormatVersion);
    put64(sector + 12, commit.sequence);
    put32(sector + 20, commit.length);
    put32(sector + 24, commit.payload_crc);
    put32(sector + HeaderCrcOffset, header_crc(sector));
    return true;
}

inline bool decode_commit(const uint8_t* sector, Commit& output) {
    output = {};
    if (!sector || !E::equal(sector, Magic, sizeof(Magic)) ||
        E::le32(sector + 8) != FormatVersion ||
        E::le32(sector + HeaderCrcOffset) != header_crc(sector)) return false;
    for (uint32_t i = 32; i < SectorSize; ++i)
        if (sector[i]) return false;
    const Commit candidate{E::le64(sector + 12), E::le32(sector + 20), E::le32(sector + 24)};
    if (!candidate.sequence || candidate.length > MaxPayloadBytes) return false;
    output = candidate;
    return true;
}

constexpr uint32_t slot_offset(uint32_t slot) {
    return slot * SlotSectors;
}

}
#endif
