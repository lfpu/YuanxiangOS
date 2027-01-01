#ifndef YUANXIANGOS_SHELL_WORKER_H
#define YUANXIANGOS_SHELL_WORKER_H

#include <stdint.h>
#include "syscall.h"

namespace YuanxiangOS::ShellWorker {

// Private versioned protocol over a dedicated duplex terminal stream.
// Both directions allow arbitrary fragmentation. No native pointers or
// compiler-dependent structure layouts cross the process boundary.
constexpr uint8_t Version = 2;
constexpr uint32_t HeaderBytes = 4;
constexpr uint32_t MaxCommandBytes = 128;
constexpr uint32_t MaxOutputBytes = 256;
constexpr uint32_t MaxPayloadBytes = MaxOutputBytes;
constexpr uint32_t MaxFrameBytes = HeaderBytes + MaxPayloadBytes;
constexpr uint32_t IoTimeoutTicks = 1000;

enum class Type : uint8_t {
    Command = 1,
    Output = 2,
    Complete = 3,
    Input = 4,
    InputEof = 5,
    Cancel = 6,
    ErrorOutput = 7
};

struct Header {
    Type type;
    uint32_t bytes;
};

inline bool valid(Type type, uint32_t bytes) {
    switch (type) {
        case Type::Command: return bytes <= MaxCommandBytes;
        case Type::Output: return bytes > 0 && bytes <= MaxOutputBytes;
        case Type::Complete: return bytes == 4;
        case Type::Input:
        case Type::ErrorOutput: return bytes > 0 && bytes <= MaxPayloadBytes;
        case Type::InputEof:
        case Type::Cancel: return bytes == 0;
    }
    return false;
}

inline bool encode(uint8_t (&data)[HeaderBytes], Type type, uint32_t bytes) {
    if (!valid(type, bytes)) return false;
    data[0] = Version;
    data[1] = static_cast<uint8_t>(type);
    data[2] = static_cast<uint8_t>(bytes);
    data[3] = static_cast<uint8_t>(bytes >> 8);
    return true;
}

inline bool decode(const uint8_t (&data)[HeaderBytes], Header& result) {
    result = {};
    if (data[0] != Version) return false;
    const auto type = static_cast<Type>(data[1]);
    const uint32_t bytes = static_cast<uint32_t>(data[2]) |
                           (static_cast<uint32_t>(data[3]) << 8);
    if (!valid(type, bytes)) return false;
    result = {type, bytes};
    return true;
}

inline void encode_status(uint8_t (&data)[4], uint32_t status) {
    for (uint32_t i = 0; i < 4; ++i)
        data[i] = static_cast<uint8_t>(status >> (8 * i));
}

inline uint32_t decode_status(const uint8_t (&data)[4]) {
    uint32_t status = 0;
    for (uint32_t i = 0; i < 4; ++i)
        status |= static_cast<uint32_t>(data[i]) << (8 * i);
    return status;
}

#if defined(__x86_64__)
// Returns a positive master endpoint or a negative ABI error. The caller
// cannot choose the executable, worker identity or inherited permissions.
inline int32_t open() {
    return UserABI::invoke(UserABI::Call::ShellWorkerOpen);
}
#endif

} // namespace YuanxiangOS::ShellWorker
#endif
