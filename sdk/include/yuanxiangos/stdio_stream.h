#ifndef YUANXIANGOS_STDIO_STREAM_H
#define YUANXIANGOS_STDIO_STREAM_H

#include "stdio.h"

namespace YuanxiangOS::UserABI::Stdio {

struct TransferResult {
    uint32_t transferred;
    int32_t status; // Zero for completion or read EOF; negative for failure.
    bool eof;
};

struct NativeStreamOps {
    int32_t read(uint32_t fd, void* data, uint32_t bytes) const { return Stdio::read(fd, data, bytes); }
    int32_t write(uint32_t fd, const void* data, uint32_t bytes) const { return Stdio::write(fd, data, bytes); }
    int32_t wait(uint32_t fd, uint32_t events, uint32_t timeout) const { return Stdio::wait(fd, events, timeout); }
    uint32_t ticks() const { return UserABI::ticks(); }
};

// A single relative timeout applies to the whole transfer. Partial progress
// is returned on failure; callers must not retransmit completed bytes.
template<class Ops = NativeStreamOps>
inline TransferResult transfer(uint32_t fd, void* destination, const void* source,
                               uint32_t bytes, uint32_t timeout, bool writing, const Ops& ops = Ops{}) {
    TransferResult result{0, 0, false};
    if (fd >= Count || timeout > UserABI::MaxSleepTicks ||
        (bytes && !(writing ? source : destination))) return {0, InvalidArgument, false};
    const uint32_t start = ops.ticks();
    uint32_t attempts = 0;
    while (result.transferred < bytes) {
        const uint32_t elapsed = ops.ticks() - start;
        if (++attempts > 65536u || (attempts > 1 && elapsed >= timeout)) {
            result.status = Tty::TimedOut;
            break;
        }
        const uint32_t remaining = bytes - result.transferred;
        const uint32_t chunk = remaining < TransferCapacity ? remaining : TransferCapacity;
        const int32_t n = writing ? ops.write(fd, static_cast<const uint8_t*>(source) + result.transferred, chunk) :
                                   ops.read(fd, static_cast<uint8_t*>(destination) + result.transferred, chunk);
        if (n > 0) {
            if (static_cast<uint32_t>(n) > chunk) { result.status = InvalidArgument; break; }
            result.transferred += static_cast<uint32_t>(n);
            continue;
        }
        if (!n) {
            result.eof = !writing;
            result.status = writing ? Tty::PeerClosed : 0;
            break;
        }
        if (n != WouldBlock) { result.status = n; break; }
        const uint32_t spent = ops.ticks() - start;
        if (spent >= timeout) { result.status = Tty::TimedOut; break; }
        const uint32_t budget = timeout - spent;
        const uint32_t slice = budget < Tty::MaxWaitTicks ? budget : Tty::MaxWaitTicks;
        const int32_t events = ops.wait(fd, (writing ? Writable : Readable) | Hangup, slice);
        if (events < 0 && events != Tty::TimedOut) { result.status = events; break; }
        if (events > 0 && writing && (events & Hangup)) { result.status = Tty::PeerClosed; break; }
        // Readable data may coexist with Hangup; drain before EOF.
    }
    return result;
}

template<class Ops = NativeStreamOps>
inline TransferResult write_all(uint32_t fd, const void* source, uint32_t bytes,
                                uint32_t timeout, const Ops& ops = Ops{}) {
    return transfer(fd, nullptr, source, bytes, timeout, true, ops);
}

template<class Ops = NativeStreamOps>
inline TransferResult read_exact(uint32_t fd, void* destination, uint32_t bytes,
                                 uint32_t timeout, const Ops& ops = Ops{}) {
    return transfer(fd, destination, nullptr, bytes, timeout, false, ops);
}

}
#endif
