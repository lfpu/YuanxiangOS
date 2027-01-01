#ifndef YUANXIANGOS_X86_AP_PREEMPT_IDT64_H
#define YUANXIANGOS_X86_AP_PREEMPT_IDT64_H

#include "ap_exception_idt64.h"
#include "../../platform/smp_timer_contract.h"

namespace YuanxiangOS::X86 {

// No DPL3 software gate exists in the non-yielding preemption fixture.
// A software INT targeting E2 must fault, not simulate timer delivery.
class ApPreemptIdt64 {
public:
    ApPreemptIdt64() noexcept = default;
    ApPreemptIdt64(const ApPreemptIdt64&) = delete;
    ApPreemptIdt64& operator=(const ApPreemptIdt64&) = delete;
    bool prepare(uintptr_t terminal,uintptr_t timer,uintptr_t spurious) noexcept {
        if (prepared_ || !valid(terminal) || !valid(timer) || !valid(spurious) ||
            terminal==timer || terminal==spurious || timer==spurious) return false;
        for (uint32_t i=0;i<256;++i) entries_[i]=gate(terminal,1);
        entries_[Platform::SmpTimerContract::Vector]=gate(timer,0);
        entries_[255]=gate(spurious,0);
        pointer_.limit=sizeof(entries_)-1;
        pointer_.base=reinterpret_cast<uintptr_t>(entries_);
        prepared_=true;
        return true;
    }
    bool prepared() const noexcept { return prepared_; }
    const DescriptorTablePointer64& pointer() const noexcept { return pointer_; }
    const ApInterruptGate64* entries() const noexcept { return entries_; }
private:
    static bool valid(uintptr_t address) noexcept {
        return address>=0x100000ULL && address<0x100000000ULL;
    }
    static ApInterruptGate64 gate(uintptr_t address,uint8_t ist) noexcept {
        return {static_cast<uint16_t>(address),0x08,ist,0x8e,
                static_cast<uint16_t>(address>>16),static_cast<uint32_t>(address>>32),0};
    }
    alignas(16) ApInterruptGate64 entries_[256]{};
    DescriptorTablePointer64 pointer_{};
    bool prepared_=false;
};

}
#endif
