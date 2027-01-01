#include "../../kernel/arch/x86/ap_exception_idt64.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::X86;

int main() {
    static_assert(!std::is_copy_constructible<ApExceptionIdt64>::value);
    static_assert(!std::is_move_constructible<ApExceptionIdt64>::value);
    ApExceptionIdt64 first, second;
    assert(!first.prepared());
    assert(!first.prepare(0));
    assert(!first.prepare(0x70000));
    assert(!first.prepare(0x100000000ULL));
    constexpr uintptr_t handler = 0x12345678;
    assert(first.prepare(handler));
    assert(second.prepare(handler));
    assert(first.prepared() && second.prepared());
    assert(!first.prepare(handler));
    assert(first.pointer().limit == 4095);
    assert(first.pointer().base == reinterpret_cast<uintptr_t>(first.entries()));
    assert(first.pointer().base != second.pointer().base);
    for (uint32_t i = 0; i < 256; ++i) {
        const auto& gate = first.entries()[i];
        const uint64_t address = uint64_t(gate.offset_low) |
            (uint64_t(gate.offset_middle) << 16) | (uint64_t(gate.offset_high) << 32);
        assert(address == handler);
        assert(gate.selector == 0x08);
        assert(gate.ist == 1);
        assert(gate.attributes == 0x8e);
        assert(gate.reserved == 0);
    }
    std::puts("[PASS] 256 isolated AP interrupt gates, IST1, private ownership and invalid-address rejection");
}
