#include <stdint.h>
#include <time.h>
#include <assert.h>

/* Host-only POSIX monotonic clock bridge.
 * Keep libc time declarations isolated from wolfSSL TIME_OVERRIDES. */
uint32_t yuanxiangos_tls_host_monotonic_ticks(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (uint32_t)((uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u);
}
