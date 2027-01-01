#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_IPI_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_IPI_H

#include <stdint.h>

namespace YuanxiangOS::Platform::ApStartup::Ipi {

constexpr uint32_t IcrLow = 0x300;
constexpr uint32_t IcrHigh = 0x310;
constexpr uint32_t DeliveryPending = 1u << 12;
constexpr uint32_t InitAssert = 0x0000C500u;
constexpr uint32_t Startup = 0x00000600u;
constexpr uint8_t FixtureVector = 0x70;

// PIT runs at 100 Hz. Two observed tick boundaries guarantee at least
// approximately one full 10 ms interval despite arbitrary initial phase.
constexpr uint32_t InitDelayTicks = 2;
constexpr uint32_t StartupDelayTicks = 2;
constexpr uint32_t HandshakeTimeoutTicks = 100;
constexpr uint32_t PollLimit = 100000000u;

struct Command {
    uint32_t high;
    uint32_t low;
};

enum class Kind : uint8_t { Init, Sipi };

// Physical destination only, no broadcast, shorthand, NMI or arbitrary IPI.
// The initial fixture accepts exactly one known non-BSP target.
inline bool encode(Kind kind, uint32_t destination, uint32_t bsp,
                   uint32_t authorized_target, uint8_t vector, Command& result) {
    result = {};
    if (destination >= 255u || bsp >= 255u || destination == bsp ||
        destination != authorized_target || vector != FixtureVector) return false;
    uint32_t low = 0;
    switch (kind) {
        case Kind::Init: low = InitAssert; break;
        case Kind::Sipi: low = Startup | vector; break;
        default: return false;
    }
    result = {destination << 24, low};
    return true;
}

inline bool delivery_idle(uint32_t low) {
    return low != UINT32_MAX && !(low & DeliveryPending);
}

inline bool elapsed(uint64_t start, uint64_t now, uint32_t ticks) {
    return now - start >= ticks;
}

}
#endif
