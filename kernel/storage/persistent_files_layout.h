#ifndef YUANXIANGOS_PERSISTENT_FILES_LAYOUT_H
#define YUANXIANGOS_PERSISTENT_FILES_LAYOUT_H

#include "persistent_layout.h"

namespace YuanxiangOS::Storage::PersistentFiles {
namespace P = Persistent;
namespace E = PartitionEncoding;

constexpr uint32_t MaxFiles = 16;
constexpr uint32_t NameCapacity = 32;
constexpr uint32_t HeaderBytes = 16;
constexpr uint32_t EntryBytes = 48;
constexpr uint32_t Version = 1;
constexpr uint32_t MaxImageBytes = P::MaxPayloadBytes;
constexpr uint32_t MaxFileBytes = MaxImageBytes - HeaderBytes - EntryBytes;
constexpr uint8_t Magic[8] = {'G','R','P','F','I','L','E','1'};

struct Entry {
    char name[NameCapacity];
    uint32_t offset;
    uint32_t length;
    uint32_t checksum;
};

struct Directory {
    uint32_t count;
    Entry entries[MaxFiles];
};

inline bool name_character(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

inline bool valid_name(const char* name) {
    if (!name || !name[0]) return false;
    uint32_t length = 0;
    while (length < NameCapacity && name[length]) {
        if (!name_character(name[length])) return false;
        ++length;
    }
    if (length == NameCapacity) return false;
    if (name[0] == '.' && (length == 1 || (length == 2 && name[1] == '.'))) return false;
    return true;
}

inline bool same_name(const char* a, const char* b) {
    for (uint32_t i = 0; i < NameCapacity; ++i) {
        if (a[i] != b[i]) return false;
        if (!a[i]) return true;
    }
    return false;
}

inline int32_t find(const Directory& directory, const char* name) {
    if (!valid_name(name) || directory.count > MaxFiles) return -1;
    for (uint32_t i = 0; i < directory.count; ++i)
        if (same_name(directory.entries[i].name, name)) return static_cast<int32_t>(i);
    return -1;
}

constexpr uint32_t data_offset(uint32_t count) {
    return HeaderBytes + count * EntryBytes;
}

inline bool encode_empty(uint8_t* output, uint32_t capacity) {
    if (!output || capacity < HeaderBytes) return false;
    for (uint32_t i = 0; i < HeaderBytes; ++i) output[i] = 0;
    for (uint32_t i = 0; i < sizeof(Magic); ++i) output[i] = Magic[i];
    P::put32(output + 8, Version);
    return true;
}

// Validate the entire canonical snapshot before publishing any directory data.
// Entry layout: name[32], offset[4], length[4], CRC32[4], reserved[4].
inline bool decode(const uint8_t* image, uint32_t length, Directory& output) {
    output = {};
    if (!image || length < HeaderBytes || length > MaxImageBytes ||
        !E::equal(image, Magic, sizeof(Magic)) || E::le32(image + 8) != Version)
        return false;
    const uint32_t count = E::le32(image + 12);
    if (count > MaxFiles || data_offset(count) > length) return false;
    Directory candidate{};
    candidate.count = count;
    uint32_t cursor = data_offset(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto* raw = image + HeaderBytes + i * EntryBytes;
        auto& entry = candidate.entries[i];
        for (uint32_t j = 0; j < NameCapacity; ++j)
            entry.name[j] = static_cast<char>(raw[j]);
        if (!valid_name(entry.name)) return false;
        bool terminated = false;
        for (uint32_t j = 0; j < NameCapacity; ++j) {
            if (!raw[j]) terminated = true;
            else if (terminated) return false;
        }
        for (uint32_t j = 0; j < i; ++j)
            if (same_name(candidate.entries[j].name, entry.name)) return false;
        entry.offset = E::le32(raw + 32);
        entry.length = E::le32(raw + 36);
        entry.checksum = E::le32(raw + 40);
        if (E::le32(raw + 44) != 0 || entry.offset != cursor ||
            entry.length > length - cursor) return false;
        if (P::crc32(image + cursor, entry.length) != entry.checksum) return false;
        cursor += entry.length;
    }
    if (cursor != length) return false;
    output = candidate;
    return true;
}

// Encode one metadata record into a caller-owned candidate image.
// The complete candidate must pass decode() before it can be committed.
inline bool encode_entry(uint8_t* image, uint32_t capacity, uint32_t count,
                         uint32_t index, const char* name, uint32_t offset,
                         uint32_t length) {
    if (!image || capacity > MaxImageBytes || count > MaxFiles || index >= count ||
        !valid_name(name) || data_offset(count) > capacity ||
        offset < data_offset(count) || offset > capacity || length > capacity - offset)
        return false;
    auto* raw = image + HeaderBytes + index * EntryBytes;
    for (uint32_t i = 0; i < EntryBytes; ++i) raw[i] = 0;
    for (uint32_t i = 0; name[i]; ++i) raw[i] = static_cast<uint8_t>(name[i]);
    P::put32(raw + 32, offset);
    P::put32(raw + 36, length);
    P::put32(raw + 40, P::crc32(image + offset, length));
    return true;
}

inline bool encode_header(uint8_t* image, uint32_t capacity, uint32_t count) {
    if (count > MaxFiles || capacity > MaxImageBytes || data_offset(count) > capacity ||
        !encode_empty(image, capacity)) return false;
    P::put32(image + 12, count);
    return true;
}

} // namespace YuanxiangOS::Storage::PersistentFiles
#endif
