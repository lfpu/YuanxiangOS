#ifndef YUANXIANGOS_USER_STDIO_H
#define YUANXIANGOS_USER_STDIO_H

#include "syscall.h"
#include "tty.h"

namespace YuanxiangOS::UserABI::Stdio {

constexpr uint32_t Stdin = 0;
constexpr uint32_t Stdout = 1;
constexpr uint32_t Stderr = 2;
constexpr uint32_t Count = 3;
constexpr uint32_t Invalid = UINT32_MAX;
constexpr uint32_t TransferCapacity = Tty::TransferCapacity;
constexpr int32_t InvalidDescriptor = -9;

// Standard descriptors are local to the calling process. They are not
// TTY endpoint tokens or VFS file handles.
constexpr uint32_t Readable = Tty::Readable;
constexpr uint32_t Writable = Tty::Writable;
constexpr uint32_t Hangup = Tty::Hangup;

inline int32_t read(uint32_t descriptor, void* destination, uint32_t bytes) {
    return invoke(Call::StandardRead, descriptor, reinterpret_cast<uintptr_t>(destination), bytes);
}

inline int32_t write(uint32_t descriptor, const void* source, uint32_t bytes) {
    return invoke(Call::StandardWrite, descriptor, reinterpret_cast<uintptr_t>(source), bytes);
}

inline int32_t wait(uint32_t descriptor, uint32_t events, uint32_t timeout_ticks) {
    return invoke(Call::StandardWait, descriptor, events, timeout_ticks);
}

inline int32_t close(uint32_t descriptor) {
    return invoke(Call::StandardClose, descriptor);
}

}
#endif
