#include "../../kernel/arch/x86/ap_runtime_idt64.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::X86;
using namespace YuanxiangOS::Platform::RuntimeIpi;

static_assert(!std::is_copy_constructible_v<ApRuntimeIdt64>);
static_assert(!std::is_move_constructible_v<ApRuntimeIdt64>);

static uintptr_t handler(const ApInterruptGate64& gate) {
    return uintptr_t(gate.offset_low) | (uintptr_t(gate.offset_middle) << 16) |
           (uintptr_t(gate.offset_high) << 32);
}

int main() {
    constexpr uintptr_t terminal = 0x12345678;
    constexpr uintptr_t probe = 0x23456789;
    constexpr uintptr_t tlb = 0x3456789a;
    constexpr uintptr_t spurious = 0x456789ab;
    ApRuntimeIdt64 idt;
    assert(!idt.prepared());
    assert(!idt.prepare(0, probe, tlb, spurious));
    assert(!idt.prepare(terminal, 0x100000000ULL, tlb, spurious));
    assert(!idt.prepare(terminal, probe, 0xfffff, spurious));
    assert(!idt.prepare(terminal, probe, tlb, 0));
    assert(!idt.prepare(terminal, terminal, tlb, spurious));
    assert(!idt.prepare(terminal, probe, probe, spurious));
    assert(!idt.prepare(terminal, probe, tlb, tlb));
    assert(idt.prepare(terminal, probe, tlb, spurious));
    assert(idt.prepared());
    assert(!idt.prepare(terminal, probe, tlb, spurious));
    std::puts("[PASS] Runtime IDT handler validation and immutable preparation");
    assert(idt.pointer().limit == 4095);
    assert(idt.pointer().base == reinterpret_cast<uintptr_t>(idt.entries()));
    assert(idt.pointer().base % 16 == 0);
    for (uint32_t vector = 0; vector < 256; ++vector) {
        const auto& gate = idt.entries()[vector];
        const bool runtime = vector == ProbeVector || vector == TlbVector || vector == 255;
        const uintptr_t expected = vector == ProbeVector ? probe : vector == TlbVector ? tlb : vector == 255 ? spurious : terminal;
        assert(handler(gate) == expected);
        assert(gate.selector == 0x08 && gate.attributes == 0x8e);
        assert(gate.reserved == 0 && gate.ist == (runtime ? 0 : 1));
    }
    std::puts("[PASS] All 256 gates verified; 253 terminal IST1 gates and three dedicated runtime gates");
    ApRuntimeIdt64 second;
    assert(second.prepare(terminal, probe, tlb, spurious));
    assert(second.pointer().base != idt.pointer().base);
    assert(handler(second.entries()[ProbeVector]) == probe);
    std::puts("[PASS] Independent AP runtime IDT storage");
    std::puts("[PASS] AP runtime IDT host acceptance 3/3");
}
