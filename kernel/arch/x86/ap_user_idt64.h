#ifndef YUANXIANGOS_X86_AP_USER_IDT64_H
#define YUANXIANGOS_X86_AP_USER_IDT64_H

#include "ap_exception_idt64.h"

namespace YuanxiangOS::X86 {

// Restricted user execution table. Only the dedicated software interrupt
// is callable from CPL3. Ordinary user exceptions use the private RSP0;
// unexpected vectors retain the terminal IST1 handler.
class ApUserIdt64 {
public:
    static constexpr uint32_t UserVector = 0x80;
    ApUserIdt64() noexcept = default;
    ApUserIdt64(const ApUserIdt64&) = delete;
    ApUserIdt64& operator=(const ApUserIdt64&) = delete;

    bool prepare(uintptr_t terminal, uintptr_t user, uintptr_t ud,
                 uintptr_t nm, uintptr_t gp, uintptr_t pf) noexcept {
        if (prepared_) return false;
        const uintptr_t handlers[] = {terminal, user, ud, nm, gp, pf};
        for (uint32_t i = 0; i < 6; ++i) {
            if (handlers[i] < 0x100000ULL || handlers[i] >= 0x100000000ULL) return false;
            for (uint32_t j = 0; j < i; ++j)
                if (handlers[i] == handlers[j]) return false;
        }
        for (uint32_t vector = 0; vector < 256; ++vector)
            entries_[vector] = make_gate(terminal, 1, 0x8e);
        entries_[6] = make_gate(ud, 0, 0x8e);
        entries_[7] = make_gate(nm, 0, 0x8e);
        entries_[13] = make_gate(gp, 0, 0x8e);
        entries_[14] = make_gate(pf, 0, 0x8e);
        entries_[UserVector] = make_gate(user, 0, 0xee);
        pointer_.limit = sizeof(entries_) - 1;
        pointer_.base = reinterpret_cast<uintptr_t>(entries_);
        prepared_ = true;
        return true;
    }
    bool prepared() const noexcept { return prepared_; }
    const DescriptorTablePointer64& pointer() const noexcept { return pointer_; }
    const ApInterruptGate64* entries() const noexcept { return entries_; }
private:
    static ApInterruptGate64 make_gate(uintptr_t address, uint8_t ist, uint8_t attributes) noexcept {
        return {static_cast<uint16_t>(address), 0x08, ist, attributes,
                static_cast<uint16_t>(address >> 16),
                static_cast<uint32_t>(address >> 32), 0};
    }
    alignas(16) ApInterruptGate64 entries_[256]{};
    DescriptorTablePointer64 pointer_{};
    bool prepared_ = false;
};

}
#endif
