#include "../../kernel/arch/x86/ap_preempt_idt64.h"
#include <cassert>
#include <cstdio>
namespace X=YuanxiangOS::X86;
namespace T=YuanxiangOS::Platform::SmpTimerContract;
int main() {
    X::ApPreemptIdt64 idt;
    constexpr uintptr_t terminal=0x101000,timer=0x102000,spurious=0x103000;
    assert(!idt.prepare(terminal,terminal,spurious));
    assert(!idt.prepare(terminal,timer,0));
    assert(!idt.prepared());
    assert(idt.prepare(terminal,timer,spurious));
    assert(idt.pointer().limit==4095);
    assert(idt.pointer().base==reinterpret_cast<uintptr_t>(idt.entries()));
    for (uint32_t i=0;i<256;++i) {
        const auto& g=idt.entries()[i];
        const uintptr_t address=uintptr_t(g.offset_low)|(uintptr_t(g.offset_middle)<<16)|(uintptr_t(g.offset_high)<<32);
        const uintptr_t expected=i==T::Vector ? timer : i==255 ? spurious : terminal;
        assert(address==expected);
        assert(g.attributes==0x8e && g.selector==8 && !g.reserved);
        assert(g.ist==(expected==terminal ? 1 : 0));
    }
    assert(!idt.prepare(terminal,timer,spurious));
    std::puts("[PASS] All 256 AP preemption gates remain DPL0");
    std::puts("[PASS] Dedicated hardware timer RSP0 gate and spurious return");
    std::puts("[PASS] All other vectors use terminal IST1 protection");
}
