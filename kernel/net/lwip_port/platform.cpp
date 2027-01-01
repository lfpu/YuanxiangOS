#include "platform.h"
#include "../../platform/clock.h"
#if defined(__x86_64__)
#include "../../platform/clock_source.h"
#endif
#include "../../port.h"
#include <stdint.h>

namespace {
void log(const char* message) {
    while (*message) {
        for (unsigned attempt = 0; attempt != 10000; ++attempt) {
            if (inb(0x3fd) & 0x20u) {
                outb(0x3f8, static_cast<uint8_t>(*message));
                break;
            }
        }
        ++message;
    }
}

bool rdrand_available() {
    uint32_t a = 1, b = 0, c = 0, d = 0;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return (c & (1u << 30)) != 0;
}

bool hardware_random(uint32_t* value) {
    if (!rdrand_available()) return false;
    for (unsigned attempt = 0; attempt != 32; ++attempt) {
        uint32_t result = 0;
        unsigned char success = 0;
        asm volatile("rdrand %0; setc %1" : "=r"(result), "=qm"(success) :: "cc");
        if (success) { *value = result; return true; }
    }
    return false;
}
}

bool yuanxiangos_network_random_ready() {
    uint32_t value = 0;
    return hardware_random(&value);
}

bool yuanxiangos_random_bytes(uint8_t* output, uint32_t bytes) {
    if (!output || !bytes || bytes > 4096u) return false;
    uint32_t offset = 0;
    while (offset < bytes) {
        uint32_t value = 0;
        if (!hardware_random(&value)) {
            volatile uint8_t* clear = output;
            for (uint32_t i = 0; i != bytes; ++i) clear[i] = 0;
            return false;
        }
        for (unsigned i = 0; i != 4 && offset < bytes; ++i) {
            output[offset++] = static_cast<uint8_t>(value >> (8u * i));
        }
        volatile uint32_t* clear = &value;
        *clear = 0;
    }
    return true;
}

extern "C" uint32_t sys_now() {
#if defined(__x86_64__)
    // Network deadlines depend on elapsed monotonic time, not on the
    // number of scheduler interrupts delivered by the active ClockEvent.
    // Preserve lwIP's unsigned 32-bit millisecond wraparound contract.
    return static_cast<uint32_t>(YuanxiangOS::Platform::ClockSource::milliseconds());
#else
    return YuanxiangOS::Platform::Clock::milliseconds32();
#endif
}

extern "C" void yuanxiangos_lwip_assert(const char* message) {
    log("[LWIP] ASSERT: ");
    log(message);
    log("\r\n");
    for (;;) asm volatile("cli; hlt" ::: "memory");
}

extern "C" uint32_t yuanxiangos_lwip_random() {
    uint32_t value = 0;
    if (hardware_random(&value)) return value;
    // No predictable fallback. This is a development fail-stop path.
    yuanxiangos_lwip_assert("Hardware randomness unavailable");
    return 0;
}
