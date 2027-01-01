#ifndef YUANXIANGOS_BLOCK_WRITE_POLICY_H
#define YUANXIANGOS_BLOCK_WRITE_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Storage::WritePolicy {

// The initial write implementation is restricted to a disposable test disk.
constexpr uint64_t FixtureSectors = 8192;
constexpr uint64_t FirstWritableSector = 4096;
constexpr uint64_t WritableSectors = 32;
constexpr uint32_t SectorBytes = 512;
constexpr uint32_t MaxRequestSectors = 8;
constexpr uint64_t SignatureSector = 2048;

inline bool requested(const char* text) {
    if (!text) return false;
    constexpr char key[] = "yuanxiangos.block_write";
    constexpr char option[] = "yuanxiangos.block_write=fixture";
    bool seen = false;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (*text) {
        while (space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        uint32_t length = 0;
        while (*text && !space(*text)) { ++text; ++length; }
        uint32_t i = 0;
        while (i < length && key[i] && token[i] == key[i]) ++i;
        if (key[i] || (i < length && token[i] != '=')) continue;
        if (seen || length != sizeof(option) - 1) return false;
        for (i = 0; i < length; ++i)
            if (token[i] != option[i]) return false;
        seen = true;
    }
    return seen;
}

constexpr bool permits(uint64_t capacity, uint64_t lba, uint32_t count) {
    if (capacity != FixtureSectors || !count || count > MaxRequestSectors || lba < FirstWritableSector) return false;
    const uint64_t relative = lba - FirstWritableSector;
    return relative < WritableSectors && uint64_t(count) <= WritableSectors - relative;
}

// Verify the complete signature sector; geometry alone is never authorization.
constexpr uint8_t signature_byte(uint32_t offset) {
    constexpr char signature[] = "GRAPHOS-DISPOSABLE-BLOCK-WRITE-FIXTURE-V1";
    return offset < sizeof(signature) - 1 ? static_cast<uint8_t>(signature[offset]) :
        static_cast<uint8_t>(offset * 73u + (offset >> 3u) * 19u + 0xa7u);
}

inline bool valid_signature(const uint8_t* data, uint32_t bytes) {
    if (!data || bytes != SectorBytes) return false;
    for (uint32_t i = 0; i < SectorBytes; ++i)
        if (data[i] != signature_byte(i)) return false;
    return true;
}

constexpr bool authorized(bool fixture_build, bool explicit_request, bool host_read_only,
                          bool flush_supported, uint64_t capacity, bool signature_valid) {
    return fixture_build && explicit_request && !host_read_only && flush_supported &&
           capacity == FixtureSectors && signature_valid;
}

}
#endif
