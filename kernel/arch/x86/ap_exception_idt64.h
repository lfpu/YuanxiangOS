#ifndef YUANXIANGOS_X86_AP_EXCEPTION_IDT64_H
#define YUANXIANGOS_X86_AP_EXCEPTION_IDT64_H

#include <stdint.h>
#include <stddef.h>
#include "cpu_descriptors64.h"

namespace YuanxiangOS::X86 {

struct __attribute__((packed)) ApInterruptGate64 {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
};

static_assert(sizeof(ApInterruptGate64) == 16);
static_assert(offsetof(ApInterruptGate64, offset_high) == 8);

// Dedicated AP terminal exception table. Every vector leads to an isolated
// non-returning handler, never to BSP scheduling or device IRQ handlers.
// Activate only after the private TSS and its IST1 have been loaded.
class ApExceptionIdt64 {
public:
    ApExceptionIdt64() = default;
    ApExceptionIdt64(const ApExceptionIdt64&) = delete;
    ApExceptionIdt64& operator=(const ApExceptionIdt64&) = delete;

    bool prepare(uintptr_t terminal_handler) {
        if (prepared_ || terminal_handler < 0x100000ULL ||
            terminal_handler >= 0x100000000ULL) return false;
        for (uint32_t i = 0; i < 256; ++i) {
            entries_[i] = {
                static_cast<uint16_t>(terminal_handler), 0x08,
                1, 0x8e,
                static_cast<uint16_t>(terminal_handler >> 16),
                static_cast<uint32_t>(terminal_handler >> 32), 0
            };
        }
        pointer_.limit = sizeof(entries_) - 1;
        pointer_.base = reinterpret_cast<uintptr_t>(entries_);
        prepared_ = true;
        return true;
    }

    bool prepared() const { return prepared_; }
    const DescriptorTablePointer64& pointer() const { return pointer_; }
    const ApInterruptGate64* entries() const { return entries_; }

private:
    alignas(16) ApInterruptGate64 entries_[256]{};
    DescriptorTablePointer64 pointer_{};
    bool prepared_ = false;
};

}
#endif
