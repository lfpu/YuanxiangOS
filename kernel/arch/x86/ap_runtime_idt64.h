#ifndef YUANXIANGOS_X86_AP_RUNTIME_IDT64_H
#define YUANXIANGOS_X86_AP_RUNTIME_IDT64_H

#include "ap_exception_idt64.h"
#include "../../platform/runtime_ipi.h"

namespace YuanxiangOS::X86 {

// Independent runtime IDT for the restricted AP acceptance environment.
// Preserve terminal handling for every vector except the two explicitly
// authorized runtime IPIs and the Local APIC spurious interrupt.
// Construct before publication, retain for the entire boot. Install only
// with local interrupts disabled and the private TSS already active.
class ApRuntimeIdt64 {
public:
    ApRuntimeIdt64() noexcept = default;
    ApRuntimeIdt64(const ApRuntimeIdt64&) = delete;
    ApRuntimeIdt64& operator=(const ApRuntimeIdt64&) = delete;
    ApRuntimeIdt64(ApRuntimeIdt64&&) = delete;
    ApRuntimeIdt64& operator=(ApRuntimeIdt64&&) = delete;

    bool prepare(uintptr_t terminal, uintptr_t probe, uintptr_t tlb,
                 uintptr_t spurious) noexcept {
        if (prepared_ || !valid_handler(terminal) || !valid_handler(probe) ||
            !valid_handler(tlb) || !valid_handler(spurious)) return false;
        if (terminal == probe || terminal == tlb || terminal == spurious ||
            probe == tlb || probe == spurious || tlb == spurious) return false;
        for (uint32_t vector = 0; vector < 256; ++vector)
            entries_[vector] = make_gate(terminal, 1);
        entries_[Platform::RuntimeIpi::ProbeVector] = make_gate(probe, 0);
        entries_[Platform::RuntimeIpi::TlbVector] = make_gate(tlb, 0);
        entries_[255] = make_gate(spurious, 0);
        pointer_.limit = sizeof(entries_) - 1;
        pointer_.base = reinterpret_cast<uintptr_t>(entries_);
        prepared_ = true;
        return true;
    }
    bool prepared() const noexcept { return prepared_; }
    const DescriptorTablePointer64& pointer() const noexcept { return pointer_; }
    const ApInterruptGate64* entries() const noexcept { return entries_; }
private:
    static bool valid_handler(uintptr_t address) noexcept {
        return address >= 0x100000ULL && address < 0x100000000ULL;
    }
    static ApInterruptGate64 make_gate(uintptr_t address, uint8_t ist) noexcept {
        return {static_cast<uint16_t>(address), 0x08, ist, 0x8e,
                static_cast<uint16_t>(address >> 16),
                static_cast<uint32_t>(address >> 32), 0};
    }
    alignas(16) ApInterruptGate64 entries_[256]{};
    DescriptorTablePointer64 pointer_{};
    bool prepared_ = false;
};

}
#endif
