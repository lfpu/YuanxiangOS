#ifndef YUANXIANGOS_PLATFORM_CPU_PRIVATE_RESOURCES_H
#define YUANXIANGOS_PLATFORM_CPU_PRIVATE_RESOURCES_H

#include <stdint.h>
#include "cpu_runtime_table.h"
#include "../arch/x86/cpu_descriptors64.h"

namespace YuanxiangOS::Platform::CpuRuntime {

constexpr uint32_t StackPageBytes = 4096;
constexpr uint32_t KernelStackPages = 8;
constexpr uint32_t IstStackPages = 4;
constexpr uint32_t PrivateStackPages = KernelStackPages + IstStackPages;
constexpr uint32_t MaxAuxiliaryStackPages = (MaxRuntimeCpus - 1) * PrivateStackPages;
static_assert(MaxAuxiliaryStackPages == 84);

enum class ResourceState : uint8_t {
    Empty,
    Prepared,
    Published,
    Quarantined
};

// Allocation callbacks are BSP main-context operations. validate() must
// establish writable supervisor RAM ownership before any memory is touched.
struct StackOperations {
    uintptr_t (*allocate)(uint32_t pages);
    bool (*validate)(uintptr_t address, uint32_t pages);
    bool (*clear)(uintptr_t address, uint32_t pages);
    bool (*release)(uintptr_t address, uint32_t pages);
};

class PrivateResources {
public:
    PrivateResources() = default;
    PrivateResources(const PrivateResources&) = delete;
    PrivateResources& operator=(const PrivateResources&) = delete;

    bool prepare(const CpuEntry& cpu, const StackOperations& ops) {
        if (!reusable() || !cpu.logical_id ||
            cpu.logical_id >= MaxRuntimeCpus || cpu.state != State::Discovered ||
            !ops.allocate || !ops.validate || !ops.clear || !ops.release) return false;
        const uintptr_t base = ops.allocate(PrivateStackPages);
        if (!base) return false;
        base_ = base;
        logical_id_ = cpu.logical_id;
        apic_id_ = cpu.apic_id;
        constexpr uint64_t bytes = uint64_t(PrivateStackPages) * StackPageBytes;
        if (base < 0x100000ULL || (base & (StackPageBytes - 1u)) ||
            uint64_t(base) >= 0x100000000ULL || bytes > 0x100000000ULL - uint64_t(base) ||
            !ops.validate(base, PrivateStackPages)) {
            rollback(ops);
            return false;
        }
        if (!ops.clear(base, PrivateStackPages)) {
            rollback(ops);
            return false;
        }
        state_ = ResourceState::Prepared;
        return true;
    }

    bool prepare_descriptors() {
        if (state_ != ResourceState::Prepared || descriptors_.prepared()) return false;
        return descriptors_.prepare(kernel_stack_top(), ist_stack_top());
    }

    // Once a startup address has been published to an AP, a timeout is
    // insufficient proof that the processor cannot still access its stack.
    bool publish() {
        if (state_ != ResourceState::Prepared || !descriptors_.prepared()) return false;
        state_ = ResourceState::Published;
        return true;
    }

    bool release_unstarted(const StackOperations& ops) {
        if (state_ == ResourceState::Empty) return true;
        if (state_ != ResourceState::Prepared) return false;
        // Descriptor objects contain internal pointers and are single-use.
        // Keep this object retired once its descriptor image was prepared.
        if (!ops.clear || !ops.release || !ops.clear(base_, PrivateStackPages) ||
            !ops.release(base_, PrivateStackPages)) {
            state_ = ResourceState::Quarantined;
            return false;
        }
        base_ = 0;
        logical_id_ = 0;
        apic_id_ = 0;
        state_ = ResourceState::Empty;
        return true;
    }

    void quarantine() {
        if (state_ != ResourceState::Empty) state_ = ResourceState::Quarantined;
    }

    ResourceState state() const { return state_; }
    uint32_t logical_id() const { return logical_id_; }
    uint32_t apic_id() const { return apic_id_; }
    uintptr_t base() const { return base_; }
    uintptr_t kernel_stack_top() const { return base_ ? base_ + KernelStackPages * StackPageBytes : 0; }
    uintptr_t ist_stack_top() const { return base_ ? base_ + PrivateStackPages * StackPageBytes : 0; }
    const X86::CpuDescriptors64& descriptors() const { return descriptors_; }
#if defined(YUANXIANGOS_SMP_FIXTURE)
    // Acceptance-only update by the owning AP with local interrupts disabled.
    // Never change the BSP TSS or another CPU's active descriptor image.
    bool set_active_kernel_stack(uintptr_t expected, uintptr_t replacement) noexcept {
        if (state_ != ResourceState::Published || descriptors_.tss().rsp0 != expected) return false;
        X86::DescriptorTablePointer64 active{};
        uintptr_t flags = 0;
        uint16_t tr = 0;
        asm volatile("sgdt %0" : "=m"(active));
        asm volatile("str %0" : "=r"(tr));
        asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
        if ((flags & (1ULL << 9)) || tr != 0x28 ||
            active.base != descriptors_.pointer().base ||
            active.limit != descriptors_.pointer().limit) return false;
        if (!descriptors_.set_kernel_stack(replacement)) return false;
        asm volatile("" ::: "memory");
        return descriptors_.tss().rsp0 == replacement;
    }
#endif
    bool reusable() const { return state_ == ResourceState::Empty && !descriptors_.prepared(); }

private:
    void rollback(const StackOperations& ops) {
        if (!ops.release(base_, PrivateStackPages)) {
            state_ = ResourceState::Quarantined;
            return;
        }
        base_ = 0;
        logical_id_ = 0;
        apic_id_ = 0;
        state_ = ResourceState::Empty;
    }

    X86::CpuDescriptors64 descriptors_{};
    uintptr_t base_ = 0;
    uint32_t logical_id_ = 0;
    uint32_t apic_id_ = 0;
    ResourceState state_ = ResourceState::Empty;
};

}
#endif
