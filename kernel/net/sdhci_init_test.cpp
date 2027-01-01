#include "sdhci_init.h"

namespace YuanxiangOS::Net::SDHCI {
namespace {
struct Fixture {
    uint16_t version = 2;
    uint32_t capabilities = (1u << 24) | (50u << 8);
    uint16_t clock = 0;
    uint8_t power = 0;
    uint8_t reset = 0;
    unsigned writes = 0;
    unsigned delays = 0;
    bool reset_stuck = false;
    bool clock_stuck = false;
};
uint8_t read8(void* context, uint16_t offset) {
    auto& f = *static_cast<Fixture*>(context);
    return offset == 0x2f ? f.reset : 0;
}
uint16_t read16(void* context, uint16_t offset) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0xfe) return f.version;
    if (offset == 0x2c) return f.clock | ((!f.clock_stuck && (f.clock & 1u)) ? 2u : 0u);
    return 0;
}
uint32_t read32(void* context, uint16_t offset) {
    return offset == 0x40 ? static_cast<Fixture*>(context)->capabilities : 0;
}
void write8(void* context, uint16_t offset, uint8_t value) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.writes;
    if (offset == 0x29) f.power = value;
    if (offset == 0x2f) f.reset = value;
}
void write16(void* context, uint16_t offset, uint16_t value) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.writes;
    if (offset == 0x2c) f.clock = value;
}
bool delay(void* context, uint32_t) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.delays;
    if (!f.reset_stuck) f.reset = 0;
    return true;
}
HostControlIO make_io(Fixture& f) {
    return {{&f, read8, read16, read32, write16, nullptr, nullptr}, write8, delay};
}
}

bool initialization_self_test() {
    uint32_t voltage = 0;
    Fixture normal;
    if (!initialize_host(make_io(normal), voltage)) return false;
    if (voltage != 0x00300000u || normal.power != 0x0fu || normal.clock != 0x3f05u) return false;
    Fixture legacy;
    legacy.version = 1;
    if (!initialize_host(make_io(legacy), voltage) || legacy.clock != 0x4005u) return false;
    Fixture high_clock;
    high_clock.capabilities = (1u << 24) | (200u << 8);
    if (!initialize_host(make_io(high_clock), voltage) || high_clock.clock != 0xfa05u) return false;
    Fixture unsupported;
    unsupported.capabilities = 50u << 8;
    if (initialize_host(make_io(unsupported), voltage) || voltage || unsupported.writes) return false;
    Fixture no_clock;
    no_clock.capabilities = 1u << 24;
    if (initialize_host(make_io(no_clock), voltage) || no_clock.writes) return false;
    Fixture reset_timeout;
    reset_timeout.reset_stuck = true;
    if (initialize_host(make_io(reset_timeout), voltage) || voltage || reset_timeout.power || reset_timeout.delays != 100) return false;
    Fixture clock_timeout;
    clock_timeout.clock_stuck = true;
    if (initialize_host(make_io(clock_timeout), voltage) || voltage || clock_timeout.power || clock_timeout.clock) return false;
    Fixture invalid_version;
    invalid_version.version = 0xffffu;
    if (initialize_host(make_io(invalid_version), voltage) || invalid_version.writes) return false;
    return true;
}
}
