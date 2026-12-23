#include "gdt.h"

namespace GraphOS {
namespace X86 {
namespace {

struct __attribute__((packed)) TablePointer {
    uint16_t limit;
    uint64_t base;
};

struct __attribute__((packed)) TaskStateSegment {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
};

static_assert(sizeof(TablePointer) == 10, "x86-64 GDTR size");
static_assert(sizeof(TaskStateSegment) == 104, "x86-64 TSS size");
static_assert(__builtin_offsetof(TaskStateSegment, rsp0) == 4, "TSS RSP0 offset");
static_assert(__builtin_offsetof(TaskStateSegment, ist) == 36, "TSS IST offset");
static_assert(__builtin_offsetof(TaskStateSegment, iomap_base) == 102, "TSS IOMAP offset");

alignas(16) uint64_t table[7]{};
alignas(16) TaskStateSegment tss{};
alignas(16) uint8_t double_fault_stack[16384]{};
TablePointer pointer{};
bool initialized = false;

void set_tss_descriptor() {
    const uint64_t base = reinterpret_cast<uintptr_t>(&tss);
    const uint64_t limit = sizeof(tss) - 1;
    table[5] = (limit & 0xFFFFu) |
        ((base & 0xFFFFFFu) << 16) |
        (0x89ULL << 40) |
        (((limit >> 16) & 0xFu) << 48) |
        (((base >> 24) & 0xFFu) << 56);
    table[6] = base >> 32;
}

}

bool GDT::initialize(uintptr_t kernel_stack_top) {
    if (initialized) return self_test();
    if (!kernel_stack_top || (kernel_stack_top & 15u)) return false;
    table[0] = 0;
    table[1] = 0x00AF9A000000FFFFULL;
    table[2] = 0x00CF92000000FFFFULL;
    table[3] = 0x00AFFA000000FFFFULL;
    table[4] = 0x00CFF2000000FFFFULL;
    tss.rsp0 = kernel_stack_top;
    tss.ist[0] = reinterpret_cast<uintptr_t>(double_fault_stack + sizeof(double_fault_stack));
    tss.iomap_base = sizeof(TaskStateSegment);
    set_tss_descriptor();
    pointer.limit = sizeof(table) - 1;
    pointer.base = reinterpret_cast<uintptr_t>(table);
    asm volatile("lgdt %0" :: "m"(pointer) : "memory");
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
    tss.rsp0 = stack_top;
}

bool GDT::self_test() {
    if (!initialized) return false;
    TablePointer current{};
    uint16_t tr = 0, cs = 0, ss = 0;
    asm volatile("sgdt %0" : "=m"(current));
    asm volatile("str %0" : "=r"(tr));
    asm volatile("movw %%cs, %0" : "=r"(cs));
    asm volatile("movw %%ss, %0" : "=r"(ss));
    if (current.base != pointer.base || current.limit != pointer.limit) return false;
    if (tr != TssSelector || cs != KernelCodeSelector || ss != KernelDataSelector) return false;
    const volatile uint64_t* active = table;
    if (((active[5] >> 40) & 0xFFu) != 0x8Bu) return false;
    if (!(table[1] & (1ULL << 53)) || (table[1] & (1ULL << 54))) return false;
    if (!(table[3] & (1ULL << 53)) || (table[3] & (1ULL << 54))) return false;
    if (!tss.rsp0 || !tss.ist[0] || (tss.ist[0] & 15u)) return false;
    if (tss.iomap_base != sizeof(TaskStateSegment)) return false;
    const uint64_t previous = tss.rsp0;
    set_kernel_stack(previous - 16);
    const bool updated = tss.rsp0 == previous - 16;
    set_kernel_stack(previous);
    return updated;
}

}
}
