#ifndef YUANXIANGOS_USER_ABI_TTY_H
#define YUANXIANGOS_USER_ABI_TTY_H

#include <stdint.h>
#include "syscall.h"

namespace YuanxiangOS::UserABI::Tty {

using Endpoint = uint32_t;
constexpr Endpoint InvalidEndpoint = 0;
constexpr Endpoint MaxEndpoint = 0x7fffffffu;
constexpr uint32_t TransferCapacity = 512;
constexpr uint32_t QueueCapacity = 2048;
constexpr uint32_t MaxColumns = 512;
constexpr uint32_t MaxRows = 256;

constexpr int32_t InvalidHandle = -9;
constexpr int32_t CapacityExceeded = -28;
constexpr int32_t PeerClosed = -32;
constexpr int32_t Busy = -16;
constexpr int32_t TimedOut = -110;
constexpr uint32_t Readable = 1u << 0;
constexpr uint32_t Writable = 1u << 1;
constexpr uint32_t Hangup = 1u << 2;
constexpr uint32_t WaitMask = Readable | Writable | Hangup;
constexpr uint32_t MaxWaitTicks = 30000;

constexpr uint32_t Master = 0;
constexpr uint32_t Slave = 1;

// Stable wire layout. Never copy the internal kernel endpoint structure.
// Endpoint tokens are granted by trusted kernel code, not chosen by callers.
struct EndpointInfo {
    uint32_t endpoint;
    uint32_t side;
    uint32_t readable_bytes;
    uint32_t writable_bytes;
    uint32_t peer_open;
    uint32_t columns;
    uint32_t rows;
    uint32_t reserved;
    uint64_t resize_sequence;
};

static_assert(sizeof(EndpointInfo) == 40, "TTY ABI layout mismatch");
static_assert(__builtin_offsetof(EndpointInfo, resize_sequence) == 32,
              "TTY ABI sequence offset mismatch");

#if defined(__x86_64__)
// Nonblocking stream operations. Positive values report transferred bytes.
// A zero-byte read with positive capacity indicates EOF; WouldBlock means
// the peer is still open but no data is currently available.
inline int32_t read(Endpoint endpoint, void* destination, uint32_t capacity) {
    return invoke(Call::TtyRead, endpoint, reinterpret_cast<uintptr_t>(destination), capacity);
}

inline int32_t write(Endpoint endpoint, const void* source, uint32_t bytes) {
    return invoke(Call::TtyWrite, endpoint, reinterpret_cast<uintptr_t>(source), bytes);
}

inline int32_t inspect(Endpoint endpoint, EndpointInfo& output) {
    return invoke(Call::TtyInspect, endpoint, reinterpret_cast<uintptr_t>(&output), sizeof(output));
}

inline int32_t resize(Endpoint endpoint, uint32_t columns, uint32_t rows) {
    return invoke(Call::TtyResize, endpoint, columns, rows);
}

// Wait for endpoint readiness without consuming a scheduling quantum.
// Timeout zero performs a nonblocking readiness check.
inline int32_t wait(Endpoint endpoint, uint32_t events, uint32_t timeout_ticks) {
    return invoke(Call::TtyWait, endpoint, events, timeout_ticks);
}

inline int32_t close(Endpoint endpoint) {
    return invoke(Call::TtyClose, endpoint);
}
#endif

} // namespace YuanxiangOS::UserABI::Tty
#endif
