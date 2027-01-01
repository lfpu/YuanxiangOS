#ifndef YUANXIANGOS_X86_CPU_DESCRIPTORS64_H
#define YUANXIANGOS_X86_CPU_DESCRIPTORS64_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::X86 {

struct __attribute__((packed)) DescriptorTablePointer64 {
    uint16_t limit;
    uint64_t base;
};

struct __attribute__((packed)) TaskStateSegment64 {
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

static_assert(sizeof(DescriptorTablePointer64) == 10);
static_assert(sizeof(TaskStateSegment64) == 104);
static_assert(offsetof(TaskStateSegment64, rsp0) == 4);
static_assert(offsetof(TaskStateSegment64, ist) == 36);
static_assert(offsetof(TaskStateSegment64, iomap_base) == 102);

constexpr uint32_t DoubleFaultStackBytes = 16384;

// Each CPU owns a separate descriptor image. Hardware activation remains
// separate because LTR changes the available TSS descriptor to busy.
// A prepared instance must never be copied or relocated.
class CpuDescriptors64 {
public:
    CpuDescriptors64() = default;
    CpuDescriptors64(const CpuDescriptors64&) = delete;
    CpuDescriptors64& operator=(const CpuDescriptors64&) = delete;

    bool prepare(uintptr_t kernel_stack_top, uintptr_t ist_stack_top) {
        if (prepared_ || !valid_stack(kernel_stack_top) || !valid_stack(ist_stack_top) ||
            kernel_stack_top == ist_stack_top) return false;
        table_[0] = 0;
        table_[1] = 0x00AF9A000000FFFFULL;
        table_[2] = 0x00CF92000000FFFFULL;
        table_[3] = 0x00AFFA000000FFFFULL;
        table_[4] = 0x00CFF2000000FFFFULL;
        tss_.rsp0 = kernel_stack_top;
        tss_.ist[0] = ist_stack_top;
        tss_.iomap_base = sizeof(TaskStateSegment64);
        const uint64_t base = reinterpret_cast<uintptr_t>(&tss_);
        const uint64_t limit = sizeof(TaskStateSegment64) - 1;
        table_[5] = (limit & 0xffffu) | ((base & 0xffffffu) << 16) |
            (0x89ULL << 40) | (((limit >> 16) & 0xfu) << 48) |
            (((base >> 24) & 0xffu) << 56);
        table_[6] = base >> 32;
        pointer_.limit = sizeof(table_) - 1;
        pointer_.base = reinterpret_cast<uintptr_t>(table_);
        prepared_ = true;
        return true;
    }

    bool set_kernel_stack(uintptr_t stack_top) {
        if (!prepared_ || !valid_stack(stack_top) || stack_top == tss_.ist[0]) return false;
        tss_.rsp0 = stack_top;
        return true;
    }

    bool prepared() const { return prepared_; }
    const DescriptorTablePointer64& pointer() const { return pointer_; }
    const TaskStateSegment64& tss() const { return tss_; }
    const uint64_t* table() const { return table_; }

private:
    static bool valid_stack(uintptr_t address) {
        if (!address || (address & 15u)) return false;
        const uint64_t value = address;
        const uint64_t upper = value >> 48;
        return upper == (((value >> 47) & 1u) ? 0xffffu : 0u);
    }

    alignas(16) uint64_t table_[7]{};
    alignas(16) TaskStateSegment64 tss_{};
    DescriptorTablePointer64 pointer_{};
    bool prepared_ = false;
};

}
#endif
