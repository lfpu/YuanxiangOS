#include "sdhci_init.h"

namespace YuanxiangOS::Net::SDHCI {

bool initialize_host(const HostControlIO& host, uint32_t& voltage_window) {
    voltage_window = 0;
    const auto& io = host.registers;
    if (!io.read8 || !io.read16 || !io.read32 || !io.write16 || !host.write8 || !host.delay_ms) return false;
    void* ctx = io.context;
    const uint16_t version = io.read16(ctx, 0xfe);
    const uint32_t capabilities = io.read32(ctx, 0x40);
    if (version == 0xffffu || capabilities == UINT32_MAX) return false;
    const unsigned spec = version & 0xffu;
    if (spec > 3) return false;
    const uint32_t base_mhz = (capabilities >> 8) & (spec >= 2 ? 0xffu : 0x3fu);
    if (!base_mhz || !(capabilities & (1u << 24))) return false;
    const uint32_t base_hz = base_mhz * 1000000u;
    uint32_t divisor = 1;
    if (spec >= 2) {
        if (base_hz > 400000u) {
            divisor = (base_hz + 799999u) / 800000u * 2u;
            if (divisor > 2046) return false;
        }
    } else {
        while (base_hz / divisor > 400000u && divisor < 256) divisor *= 2;
        if (base_hz / divisor > 400000u) return false;
    }
    const uint32_t encoded = divisor == 1 ? 0 : divisor / 2;
    const uint16_t clock = static_cast<uint16_t>(((encoded & 0xffu) << 8) | ((encoded & 0x300u) >> 2));
    // No hardware changes occur before capabilities and clock are validated.
    io.write16(ctx, 0x38, 0);
    io.write16(ctx, 0x3a, 0);
    io.write16(ctx, 0x2c, 0);
    host.write8(ctx, 0x29, 0);
    host.write8(ctx, 0x2f, 1);
    bool reset = false;
    for (unsigned attempt = 0; attempt != 100; ++attempt) {
        if (!(io.read8(ctx, 0x2f) & 1u)) { reset = true; break; }
        if (!host.delay_ms(ctx, 1)) return false;
    }
    if (!reset) return false;
    host.write8(ctx, 0x28, 0);
    host.write8(ctx, 0x2e, 0x0e);
    host.write8(ctx, 0x29, 0x0e);
    host.write8(ctx, 0x29, 0x0f);
    if (!host.delay_ms(ctx, 10)) {
        host.write8(ctx, 0x29, 0);
        return false;
    }
    io.write16(ctx, 0x2c, clock | 1u);
    bool stable = false;
    for (unsigned attempt = 0; attempt != 100; ++attempt) {
        if (io.read16(ctx, 0x2c) & 2u) { stable = true; break; }
        if (!host.delay_ms(ctx, 1)) break;
    }
    if (!stable) {
        io.write16(ctx, 0x2c, 0);
        host.write8(ctx, 0x29, 0);
        return false;
    }
    io.write16(ctx, 0x2c, clock | 5u);
    io.write16(ctx, 0x32, 0xffffu);
    io.write16(ctx, 0x30, 0xffffu);
    io.write16(ctx, 0x34, 0x803bu);
    io.write16(ctx, 0x36, 0xffffu);
    if (!host.delay_ms(ctx, 10)) {
        io.write16(ctx, 0x2c, 0);
        host.write8(ctx, 0x29, 0);
        return false;
    }
    voltage_window = 0x00300000u;
    return true;
}
}
