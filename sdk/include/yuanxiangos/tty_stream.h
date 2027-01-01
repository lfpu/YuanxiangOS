#ifndef YUANXIANGOS_TTY_STREAM_H
#define YUANXIANGOS_TTY_STREAM_H

#include "tty.h"

#if defined(__x86_64__)
namespace YuanxiangOS::UserABI::Tty {

// Exact-length stream transfers share one absolute time budget. Partial
// reads and writes never silently lose data or restart the deadline.
inline int32_t remaining_ticks(uint32_t deadline) {
    return static_cast<int32_t>(deadline - UserABI::ticks());
}

inline bool write_all(Endpoint endpoint, const void* source, uint32_t bytes,
                      uint32_t deadline) {
    if (!source && bytes) return false;
    const auto* data = static_cast<const uint8_t*>(source);
    uint32_t attempts = 0;
    while (bytes && attempts++ < 65536u) {
        const uint32_t chunk = bytes < TransferCapacity ? bytes : TransferCapacity;
        const int32_t result = write(endpoint, data, chunk);
        if (result > 0 && static_cast<uint32_t>(result) <= chunk) {
            data += result;
            bytes -= static_cast<uint32_t>(result);
            continue;
        }
        if (result != UserABI::WouldBlock) return false;
        const int32_t remaining = remaining_ticks(deadline);
        if (remaining <= 0) return false;
        const uint32_t timeout = static_cast<uint32_t>(remaining) < MaxWaitTicks ?
            static_cast<uint32_t>(remaining) : MaxWaitTicks;
        const int32_t events = wait(endpoint, Writable, timeout);
        if (events <= 0 || (events & Hangup)) return false;
    }
    return bytes == 0;
}

inline bool read_exact(Endpoint endpoint, void* destination, uint32_t bytes,
                       uint32_t deadline) {
    if (!destination && bytes) return false;
    auto* data = static_cast<uint8_t*>(destination);
    uint32_t attempts = 0;
    while (bytes && attempts++ < 65536u) {
        const uint32_t chunk = bytes < TransferCapacity ? bytes : TransferCapacity;
        const int32_t result = read(endpoint, data, chunk);
        if (result > 0 && static_cast<uint32_t>(result) <= chunk) {
            data += result;
            bytes -= static_cast<uint32_t>(result);
            continue;
        }
        if (result != UserABI::WouldBlock) return false;
        const int32_t remaining = remaining_ticks(deadline);
        if (remaining <= 0) return false;
        const uint32_t timeout = static_cast<uint32_t>(remaining) < MaxWaitTicks ?
            static_cast<uint32_t>(remaining) : MaxWaitTicks;
        // Hangup may coexist with readable buffered data. The next read
        // drains those bytes before observing EOF.
        const int32_t events = wait(endpoint, Readable, timeout);
        if (events <= 0) return false;
    }
    return bytes == 0;
}

} // namespace YuanxiangOS::UserABI::Tty
#endif
#endif
