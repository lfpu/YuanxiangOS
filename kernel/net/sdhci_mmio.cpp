#include "sdhci_mmio.h"
#include "../platform/mmio_range.h"
#include "../memory/virtual_memory.h"
#include "../platform/clock.h"
#include "../platform/monotonic_deadline.h"
#include "../platform/clock_source.h"

namespace YuanxiangOS::Net::SDHCI {
namespace {
constexpr uint32_t RegisterBytes = 256;

template<typename T> volatile T* reg(void* context, uint16_t offset) {
    if (!context || offset > RegisterBytes - sizeof(T) || offset % sizeof(T)) return nullptr;
    const uintptr_t base = static_cast<MmioContext*>(context)->base;
    if (!base) return nullptr;
    return reinterpret_cast<volatile T*>(base + offset);
}
uint8_t read8(void* context, uint16_t offset) {
    auto* p = reg<uint8_t>(context, offset);
    return p ? *p : UINT8_MAX;
}
uint16_t read16(void* context, uint16_t offset) {
    auto* p = reg<uint16_t>(context, offset);
    return p ? *p : UINT16_MAX;
}
uint32_t read32(void* context, uint16_t offset) {
    auto* p = reg<uint32_t>(context, offset);
    return p ? *p : UINT32_MAX;
}
void write8(void* context, uint16_t offset, uint8_t value) {
    auto* p = reg<uint8_t>(context, offset);
    if (p) *p = value;
}
void write16(void* context, uint16_t offset, uint16_t value) {
    auto* p = reg<uint16_t>(context, offset);
    if (p) *p = value;
}
void write32(void* context, uint16_t offset, uint32_t value) {
    auto* p = reg<uint32_t>(context, offset);
    if (p) *p = value;
}
// Preserve CommandIO's 100 Hz time unit and unsigned wraparound,
// but derive elapsed time from ClockSource instead of scheduler events.
uint32_t ticks(void*) {
    return static_cast<uint32_t>(Platform::ClockSource::milliseconds() /
                                 Platform::Clock::TickMilliseconds);
}
bool delay_ms(void*, uint32_t milliseconds) {
    if (!milliseconds) return true;
    if (milliseconds > 1000) return false;
    // Preserve the conservative minimum delay across HPET operation,
    // coarse PIT resolution and runtime clock-source fallback.
    const uint32_t required = ((milliseconds + 9u) / 10u + 1u) * 10u;
    const Platform::MonotonicDeadline deadline(required);
    for (uint32_t attempt = 0; attempt != 10000000u; ++attempt) {
        if (deadline.expired()) return true;
        asm volatile("pause" ::: "memory");
    }
    // Fail safely when interrupts or timer advancement are unavailable.
    return false;
}
}

bool prepare_mmio(MmioContext& context, uint64_t base, uint64_t length, HostControlIO& output) {
    output = {};
    context.base = 0;
    if (length < RegisterBytes || (base & 255u) || !Platform::supported_mmio_range(base, length)) return false;
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    if (!root) return false;
    const uint64_t end = base + RegisterBytes - 1u;
    const auto first = Memory::VirtualMemory::translate(root, static_cast<uintptr_t>(base));
    const auto last = Memory::VirtualMemory::translate(root, static_cast<uintptr_t>(end));
    if (!first.present || first.user || !first.writable || first.physical != base) return false;
    if (!last.present || last.user || !last.writable || last.physical != end) return false;
    if (!Memory::VirtualMemory::mmio_mapping(static_cast<uintptr_t>(base)) ||
        !Memory::VirtualMemory::mmio_mapping(static_cast<uintptr_t>(end))) return false;
    context.base = static_cast<uintptr_t>(base);
    output = {{&context, read8, read16, read32, write16, write32, ticks}, write8, delay_ms};
    return true;
}
}

namespace YuanxiangOS::Net::SDHCI {
bool mmio_self_test() {
    MmioContext context = {};
    HostControlIO io = {};
    const uint64_t invalid_bases[] = {0, 0x100000, 0xbfffff00, 0xfe100001, 0x100000000ULL};
    for (uint64_t base : invalid_bases) {
        if (prepare_mmio(context, base, 256, io)) return false;
        if (context.base || io.registers.context || io.write8) return false;
    }
    if (prepare_mmio(context, 0xfe100000, 255, io)) return false;
    if (prepare_mmio(context, 0xffffff00, 257, io)) return false;
    if (prepare_mmio(context, 0xfe100000, UINT64_MAX, io)) return false;
    if (Memory::VirtualMemory::mmio_mapping(0)) return false;
    if (Memory::VirtualMemory::mmio_mapping(Memory::UserAddressStart)) return false;
    // Inspect page tables only. Never dereference a synthetic MMIO address.
    if (!Memory::VirtualMemory::mmio_mapping(0xfe100000)) return false;
    if (!prepare_mmio(context, 0xfe100000, 256, io)) return false;
    if (context.base != 0xfe100000 || io.registers.context != &context) return false;
    if (!io.registers.read8 || !io.registers.read16 || !io.registers.read32 || !io.registers.write16 || !io.registers.write32 || !io.write8 || !io.delay_ms) return false;
    if (io.registers.read8(&context, 256) != UINT8_MAX) return false;
    if (io.registers.read16(&context, 255) != UINT16_MAX) return false;
    if (io.registers.read32(&context, 254) != UINT32_MAX) return false;
    // Invalid register offsets must not trigger physical writes.
    io.write8(&context, 256, 0);
    io.registers.write16(&context, 255, 0);
    io.registers.write32(&context, 254, 0);
    context.base = 0;
    if (io.registers.read32(&context, 0) != UINT32_MAX) return false;
    return true;
}
}
