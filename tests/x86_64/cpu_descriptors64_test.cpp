#include "../../kernel/arch/x86/cpu_descriptors64.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::X86;

static uint64_t tss_base(const CpuDescriptors64& cpu) {
    const uint64_t low = cpu.table()[5];
    return ((low >> 16) & 0xffffffu) | (((low >> 56) & 0xffu) << 24) |
        (cpu.table()[6] << 32);
}

int main() {
    static_assert(!std::is_copy_constructible<CpuDescriptors64>::value);
    static_assert(!std::is_copy_assignable<CpuDescriptors64>::value);
    static_assert(!std::is_move_constructible<CpuDescriptors64>::value);
    CpuDescriptors64 cpus[8];
    alignas(16) static uint8_t stacks[8][32768];
    alignas(16) static uint8_t ist[8][DoubleFaultStackBytes];
    for (uint32_t i = 0; i < 8; ++i) {
        const auto rsp = reinterpret_cast<uintptr_t>(stacks[i] + sizeof(stacks[i]));
        const auto ist_top = reinterpret_cast<uintptr_t>(ist[i] + sizeof(ist[i]));
        auto& cpu = cpus[i];
        assert(!cpu.prepared());
        assert(!cpu.set_kernel_stack(rsp));
        assert(cpu.prepare(rsp, ist_top));
        assert(cpu.prepared());
        assert(!cpu.prepare(rsp, ist_top));
        assert(cpu.pointer().limit == 55);
        assert(cpu.pointer().base == reinterpret_cast<uintptr_t>(cpu.table()));
        assert(cpu.table()[0] == 0);
        assert(cpu.table()[1] == 0x00AF9A000000FFFFULL);
        assert(cpu.table()[2] == 0x00CF92000000FFFFULL);
        assert(cpu.table()[3] == 0x00AFFA000000FFFFULL);
        assert(cpu.table()[4] == 0x00CFF2000000FFFFULL);
        assert(tss_base(cpu) == reinterpret_cast<uintptr_t>(&cpu.tss()));
        assert((cpu.table()[5] & 0xffffu) == 103);
        assert(((cpu.table()[5] >> 40) & 0xffu) == 0x89u);
        assert(cpu.tss().rsp0 == rsp);
        assert(cpu.tss().ist[0] == ist_top);
        assert(cpu.tss().iomap_base == 104);
        for (uint32_t j = 1; j < 7; ++j) assert(cpu.tss().ist[j] == 0);
        for (uint32_t j = 0; j < i; ++j) {
            assert(cpu.pointer().base != cpus[j].pointer().base);
            assert(tss_base(cpu) != tss_base(cpus[j]));
            assert(cpu.tss().rsp0 != cpus[j].tss().rsp0);
            assert(cpu.tss().ist[0] != cpus[j].tss().ist[0]);
        }
    }
    std::puts("[PASS] Eight independent GDT/TSS images, RSP0/IST stacks and descriptor encoding");
    const uint64_t other_rsp = cpus[1].tss().rsp0;
    const uint64_t first_rsp = cpus[0].tss().rsp0;
    assert(cpus[0].set_kernel_stack(first_rsp - 16));
    assert(cpus[0].tss().rsp0 == first_rsp - 16);
    assert(cpus[1].tss().rsp0 == other_rsp);
    assert(!cpus[0].set_kernel_stack(0));
    assert(!cpus[0].set_kernel_stack(first_rsp - 1));
    assert(!cpus[0].set_kernel_stack(0x0000800000000000ULL));
    assert(!cpus[0].set_kernel_stack(0xffff000000000000ULL));
    assert(!cpus[0].set_kernel_stack(cpus[0].tss().ist[0]));
    assert(cpus[0].tss().rsp0 == first_rsp - 16);
    std::puts("[PASS] RSP0 update isolation and invalid stack rejection");
    CpuDescriptors64 invalid;
    assert(!invalid.prepare(0, 0x2000));
    assert(!invalid.prepare(0x1000, 0));
    assert(!invalid.prepare(0x1001, 0x2000));
    assert(!invalid.prepare(0x1000, 0x2001));
    assert(!invalid.prepare(0x1000, 0x1000));
    assert(!invalid.prepare(0x0000800000000000ULL, 0x2000));
    assert(!invalid.prepared());
    assert(invalid.prepare(0x1000, 0x2000));
    std::puts("[PASS] Transactional descriptor preparation and noncopyable ownership");
    return 0;
}
