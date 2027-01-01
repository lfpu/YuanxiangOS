#include "../../kernel/arch/x86/ap_user_idt64.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using YuanxiangOS::X86::ApUserIdt64;
using YuanxiangOS::X86::ApInterruptGate64;

static uintptr_t address(const ApInterruptGate64& gate) {
    return uintptr_t(gate.offset_low) | (uintptr_t(gate.offset_middle) << 16) |
           (uintptr_t(gate.offset_high) << 32);
}

int main() {
    static_assert(!std::is_copy_constructible<ApUserIdt64>::value);
    static_assert(!std::is_move_constructible<ApUserIdt64>::value);
    constexpr uintptr_t terminal = 0x101000;
    constexpr uintptr_t user = 0x102000;
    constexpr uintptr_t ud = 0x103000;
    constexpr uintptr_t nm = 0x104000;
    constexpr uintptr_t gp = 0x105000;
    constexpr uintptr_t pf = 0x106000;
    ApUserIdt64 idt;
    assert(!idt.prepared());
    assert(!idt.prepare(0, user, ud, nm, gp, pf));
    assert(!idt.prepare(terminal, terminal, ud, nm, gp, pf));
    assert(!idt.prepare(terminal, user, ud, nm, gp, 0x100000000ULL));
    assert(!idt.prepared());
    assert(idt.prepare(terminal, user, ud, nm, gp, pf));
    assert(idt.prepared());
    assert(idt.pointer().limit == 4095);
    assert(idt.pointer().base == reinterpret_cast<uintptr_t>(idt.entries()));
    for (uint32_t i = 0; i < 256; ++i) {
        const auto& gate = idt.entries()[i];
        uintptr_t expected = terminal;
        if (i == 6) expected = ud;
        if (i == 7) expected = nm;
        if (i == 13) expected = gp;
        if (i == 14) expected = pf;
        if (i == ApUserIdt64::UserVector) expected = user;
        assert(address(gate) == expected);
        assert(gate.selector == 0x08);
        assert(gate.reserved == 0);
        assert(gate.ist == (expected == terminal ? 1 : 0));
        assert(gate.attributes == (i == ApUserIdt64::UserVector ? 0xee : 0x8e));
    }
    assert(!idt.prepare(terminal, user, ud, nm, gp, pf));
    assert(address(idt.entries()[ApUserIdt64::UserVector]) == user);
    std::puts("[PASS] All 256 restricted AP user IDT gates verified");
    std::puts("[PASS] Exclusive DPL3 software gate and private RSP0 exception policy");
    std::puts("[PASS] Invalid handlers, aliasing and repeated preparation rejected");
}
