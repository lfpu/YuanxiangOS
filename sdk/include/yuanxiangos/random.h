#ifndef YUANXIANGOS_USER_RANDOM_H
#define YUANXIANGOS_USER_RANDOM_H

#include "syscall.h"

namespace YuanxiangOS::UserABI {
constexpr uint32_t MaxRandomBytes = 256;
constexpr int32_t RandomUnavailable = -5;

#if defined(__x86_64__)
// Return the exact requested byte count on success, or a negative error.
// This is a hardware RNG primitive, not a complete SSH DRBG.
inline int32_t get_random(void* output, uint32_t bytes) {
    return invoke(Call::GetRandom, reinterpret_cast<uintptr_t>(output), bytes);
}
#endif

}
#endif
