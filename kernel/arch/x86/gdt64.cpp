#include "gdt.h"
#include "cpu_descriptors64.h"

namespace YuanxiangOS::X86 {
namespace {

// Only the BSP may activate descriptors in Phase 5.1. The descriptor
// representation is reusable for APs, but AP activation is not enabled.
CpuDescriptors64 bsp_descriptors;
alignas(16) uint8_t double_fault_stack[DoubleFaultStackBytes];
bool initialized = false;

}

bool GDT::initialize(uintptr_t kernel_stack_top) {
    if (initialized) return self_test();
    const uintptr_t ist_top = reinterpret_cast<uintptr_t>(double_fault_stack + sizeof(double_fault_stack));
    if (!bsp_descriptors.prepare(kernel_stack_top, ist_top)) return false;
    asm volatile("lgdt %0" :: "m"(bsp_descriptors.pointer()) : "memory");
    asm volatile(
        "movw $0x10, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%ss\n\t"
        "xor %%eax, %%eax\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw $0x28, %%ax\n\t"
        "ltr %%ax"
        ::: "rax", "memory", "cc");
    initialized = true;
    return self_test();
}

void GDT::set_kernel_stack(uintptr_t stack_top) {
    // Existing callers provide aligned, kernel-owned process stacks.
    // Invalid updates must not silently leave an old process stack active.
    if (!initialized || !bsp_descriptors.set_kernel_stack(stack_top)) {
        for (;;) asm volatile("cli; hlt" ::: "memory");
    }
}

bool GDT::self_test() {
    if (!initialized || !bsp_descriptors.prepared()) return false;
    DescriptorTablePointer64 current{};
    uint16_t tr = 0, cs = 0, ss = 0;
    asm volatile("sgdt %0" : "=m"(current));
    asm volatile("str %0" : "=r"(tr));
    asm volatile("movw %%cs, %0" : "=r"(cs));
    asm volatile("movw %%ss, %0" : "=r"(ss));
    const auto& pointer = bsp_descriptors.pointer();
    if (current.base != pointer.base || current.limit != pointer.limit) return false;
    if (tr != TssSelector || cs != KernelCodeSelector || ss != KernelDataSelector) return false;
    const volatile uint64_t* active = bsp_descriptors.table();
    // LTR must have changed this CPU's available TSS into a busy TSS.
    if (((active[5] >> 40) & 0xffu) != 0x8bu) return false;
    if (!(active[1] & (1ULL << 53)) || (active[1] & (1ULL << 54))) return false;
    if (!(active[3] & (1ULL << 53)) || (active[3] & (1ULL << 54))) return false;
    const auto& tss = bsp_descriptors.tss();
    const uint64_t expected_base = reinterpret_cast<uintptr_t>(&tss);
    const uint64_t actual_base = ((active[5] >> 16) & 0xffffffu) |
        (((active[5] >> 56) & 0xffu) << 24) | (active[6] << 32);
    if (actual_base != expected_base || (active[5] & 0xffffu) != sizeof(TaskStateSegment64) - 1) return false;
    if (!tss.rsp0 || !tss.ist[0] || (tss.rsp0 & 15u) || (tss.ist[0] & 15u)) return false;
    if (tss.ist[0] != reinterpret_cast<uintptr_t>(double_fault_stack + sizeof(double_fault_stack))) return false;
    if (tss.iomap_base != sizeof(TaskStateSegment64)) return false;
    const uint64_t previous = tss.rsp0;
    if (!bsp_descriptors.set_kernel_stack(previous - 16)) return false;
    const bool updated = tss.rsp0 == previous - 16;
    const bool restored = bsp_descriptors.set_kernel_stack(previous);
    return updated && restored && tss.rsp0 == previous;
}

}
