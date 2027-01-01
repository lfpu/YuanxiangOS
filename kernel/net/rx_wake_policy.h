#ifndef YUANXIANGOS_NET_RX_WAKE_POLICY_H
#define YUANXIANGOS_NET_RX_WAKE_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Net {

struct RxWakeState {
    bool active=false;
    bool interrupt_mode=false;
    bool pending=false;
    bool fault=false;
    uint64_t last_scan_ms=0;
};

// Advisory receive-service deadline. Never acknowledges device interrupts,
// accesses DMA descriptors or changes interrupt ownership.
constexpr uint64_t rx_wake_delay(const RxWakeState& state,uint64_t now_ns) noexcept {
    if (!state.active) return UINT64_MAX;
    if (state.pending || state.fault || now_ns==UINT64_MAX) return 0;
    if (!state.interrupt_mode) return 10000000ULL;
    const uint64_t now_ms=now_ns/1000000ULL;
    if (now_ms<state.last_scan_ms) return 0;
    const uint64_t elapsed=now_ms-state.last_scan_ms;
    if (elapsed>=20u) return 0;
    // Match the driver's existing integer-millisecond watchdog boundary.
    return (20u-elapsed)*1000000ULL-now_ns%1000000ULL;
}

}
#endif
