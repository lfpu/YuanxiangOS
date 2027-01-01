#ifndef YUANXIANGOS_PARTITION_ENCODING_H
#define YUANXIANGOS_PARTITION_ENCODING_H

#include <stdint.h>

namespace YuanxiangOS::Storage::PartitionEncoding {

// Parse disk bytes explicitly: no packed-struct aliasing or alignment assumptions.
constexpr uint16_t le16(const uint8_t* bytes) {
    return uint16_t(bytes[0]) | (uint16_t(bytes[1]) << 8);
}

constexpr uint32_t le32(const uint8_t* bytes) {
    return uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
           (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}

constexpr uint64_t le64(const uint8_t* bytes) {
    return uint64_t(le32(bytes)) | (uint64_t(le32(bytes + 4)) << 32);
}

constexpr bool valid_range(uint64_t first, uint64_t count, uint64_t capacity) {
    return count != 0 && first < capacity && count <= capacity - first;
}

// Subtraction-based overlap checking avoids overflow of end-LBA arithmetic.
constexpr bool overlap(uint64_t first_a, uint64_t count_a,
                       uint64_t first_b, uint64_t count_b) {
    if (!count_a || !count_b) return false;
    return first_a <= first_b ? first_b - first_a < count_a
                              : first_a - first_b < count_b;
}

constexpr bool zero(const uint8_t* data, uint32_t bytes) {
    uint8_t combined = 0;
    for (uint32_t i = 0; i < bytes; ++i) combined |= data[i];
    return combined == 0;
}

constexpr bool equal(const uint8_t* a, const uint8_t* b, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes; ++i) {
        if (a[i] != b[i]) return false;
    }
    return true;
}

// IEEE CRC-32 used by GPT. Incremental operation avoids allocating a
// complete partition entry array and supports bounded sector streaming.
class Crc32 {
public:
    constexpr void update(uint8_t byte) {
        state_ ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit)
            state_ = (state_ >> 1) ^ ((state_ & 1u) ? 0xedb88320u : 0u);
    }

    constexpr void update(const uint8_t* data, uint32_t bytes) {
        for (uint32_t i = 0; i < bytes; ++i) update(data[i]);
    }

    constexpr uint32_t value() const { return state_ ^ 0xffffffffu; }

private:
    uint32_t state_ = 0xffffffffu;
};

static_assert(valid_range(1, 127, 128));
static_assert(!valid_range(UINT64_MAX, 2, 128));
static_assert(!valid_range(UINT64_MAX - 1, 2, UINT64_MAX));
static_assert(overlap(10, 5, 14, 2));
static_assert(!overlap(10, 5, 15, 2));

}
#endif
