#ifndef YUANXIANGOS_USER_FILE_DESCRIPTOR_H
#define YUANXIANGOS_USER_FILE_DESCRIPTOR_H

#include "syscall.h"

namespace YuanxiangOS::UserABI::FileDescriptor {

constexpr uint32_t PathCapacity = 128;
constexpr uint32_t ReadCapacity = 512;
constexpr uint32_t MaxFiles = 8;
constexpr uint32_t ReadOnly = 0;
constexpr int32_t InvalidDescriptor = -9;
constexpr int32_t TooManyFiles = -24;
constexpr int32_t SystemFileLimit = -23;
constexpr int32_t NotFound = -2;
constexpr int32_t IsDirectory = -21;
constexpr int32_t IoError = -5;

#if defined(__x86_64__)
// Returns a positive process-owned token or a negative error.
inline int32_t open(const char (&path)[PathCapacity]) {
    return invoke(Call::FileDescriptorOpen, reinterpret_cast<uintptr_t>(path), sizeof(path), ReadOnly);
}

// Returns bytes copied, zero at EOF, or a negative error.
inline int32_t read(uint32_t descriptor, void* output, uint32_t bytes) {
    return invoke(Call::FileDescriptorRead, descriptor, reinterpret_cast<uintptr_t>(output), bytes);
}

// Absolute byte offset. Seeking beyond EOF is not supported in this version.
inline int32_t seek(uint32_t descriptor, uint64_t offset) {
    return invoke(Call::FileDescriptorSeek, descriptor, offset);
}

inline int32_t close(uint32_t descriptor) {
    return invoke(Call::FileDescriptorClose, descriptor);
}
#endif

}
#endif
