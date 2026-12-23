#include "gdt.h"

namespace GraphOS {
namespace X86 {
namespace {

struct __attribute__((packed)) SegmentDescriptor {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high;
};

struct __attribute__((packed)) TablePointer {
    uint16_t limit;
    uint32_t base;
};

struct __attribute__((packed)) TaskStateSegment {
    uint32_t previous;
    uint32_t esp0, ss0;
    uint32_t esp1, ss1;
    uint32_t esp2, ss2;
    uint32_t cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx;
    uint32_t esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs;
    uint32_t ldt;
    uint16_t trap;
    uint16_t iomap_base;
};

static_assert(sizeof(SegmentDescriptor) == 8, "Invalid GDT descriptor size");
static_assert(sizeof(TablePointer) == 6, "Invalid GDTR size");
static_assert(sizeof(TaskStateSegment) == 104, "Invalid x86 TSS size");
static_assert(__builtin_offsetof(TaskStateSegment, esp0) == 4, "Invalid TSS ESP0 offset");
static_assert(__builtin_offsetof(TaskStateSegment, iomap_base) == 102, "Invalid TSS IOMAP offset");

alignas(16) SegmentDescriptor table[6] = {};
alignas(16) TaskStateSegment tss = {};
TablePointer pointer = {};
bool initialized = false;

void set_descriptor(uint32_t index, uint32_t base, uint32_t limit,
                    uint8_t access, uint8_t flags) {
    auto& d = table[index];
    d.limit_low = static_cast<uint16_t>(limit);
    d.base_low = static_cast<uint16_t>(base);
    d.base_middle = static_cast<uint8_t>(base >> 16);
    d.access = access;
    d.granularity = static_cast<uint8_t>(((limit >> 16) & 0x0F) | (flags & 0xF0));
    d.base_high = static_cast<uint8_t>(base >> 24);
}

}

bool GDT::initialize(uintptr_t kernel_stack_top) {
    if (initialized) return self_test();
    if (!kernel_stack_top || (kernel_stack_top & 0x0F)) return false;

    set_descriptor(0, 0, 0, 0, 0);
    set_descriptor(1, 0, 0xFFFFF, 0x9A, 0xC0);
    set_descriptor(2, 0, 0xFFFFF, 0x92, 0xC0);
    set_descriptor(3, 0, 0xFFFFF, 0xFA, 0xC0);
    set_descriptor(4, 0, 0xFFFFF, 0xF2, 0xC0);

    tss.ss0 = KernelDataSelector;
    tss.esp0 = kernel_stack_top;
    // No I/O permission bitmap exists inside the TSS limit.
    // Ring 3 code with IOPL=0 therefore cannot access I/O ports.
    tss.iomap_base = sizeof(TaskStateSegment);
    set_descriptor(5, reinterpret_cast<uint32_t>(&tss),
                   sizeof(TaskStateSegment) - 1, 0x89, 0);

    pointer.limit = sizeof(table) - 1;
    pointer.base = reinterpret_cast<uint32_t>(table);

    // Existing CS remains valid because selector 0x08 has identical attributes.
    asm volatile("lgdt %0" : : "m"(pointer) : "memory");
    asm volatile(
        "movw $0x10, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %%ax, %%ss\n\t"
        "movw $0x28, %%ax\n\t"
        "ltr %%ax"
        : : : "eax", "memory");

    initialized = true;
    return self_test();
}

void GDT::set_kernel_stack(uintptr_t stack_top) {
    tss.esp0 = stack_top;
}

bool GDT::self_test() {
    if (!initialized) return false;
    TablePointer current = {};
    uint16_t tr = 0, cs = 0, ss = 0;
    asm volatile("sgdt %0" : "=m"(current));
    asm volatile("str %0" : "=r"(tr));
    asm volatile("movw %%cs, %0" : "=r"(cs));
    asm volatile("movw %%ss, %0" : "=r"(ss));
    if (current.base != pointer.base || current.limit != pointer.limit) return false;
    if (tr != TssSelector || cs != KernelCodeSelector || ss != KernelDataSelector) return false;
    if (table[5].access != 0x8B) return false; // LTR marks the TSS busy.
    if (table[3].access != 0xFA || table[4].access != 0xF2) return false;
    if (!tss.esp0 || tss.ss0 != KernelDataSelector) return false;
    if (tss.iomap_base != sizeof(TaskStateSegment)) return false;
    const uint32_t original = tss.esp0;
    set_kernel_stack(original - 16);
    const bool updated = tss.esp0 == original - 16;
    set_kernel_stack(original);
    return updated;
}

}
}
