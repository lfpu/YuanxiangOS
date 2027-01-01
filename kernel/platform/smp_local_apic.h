#ifndef YUANXIANGOS_PLATFORM_SMP_LOCAL_APIC_H
#define YUANXIANGOS_PLATFORM_SMP_LOCAL_APIC_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error SMP Local APIC access is acceptance-only
#endif

#include <stdint.h>
#include "runtime_ipi.h"
#include "../sync/atomic.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform::SmpFixture {

// Restricted per-CPU xAPIC access. The BSP must independently verify
// the physical MMIO mapping before publishing its address to APs.
// This class never modifies IOAPIC routing or BSP device IRQ accounting.
class LocalApic {
public:
    static constexpr uint32_t Id = 0x20;
    static constexpr uint32_t Version = 0x30;
    static constexpr uint32_t Tpr = 0x80;
    static constexpr uint32_t Eoi = 0xb0;
    static constexpr uint32_t Svr = 0xf0;
    static constexpr uint32_t Isr = 0x100;
    static constexpr uint32_t Irr = 0x200;
    static constexpr uint32_t LvtMask = 1u << 16;
    static constexpr uint32_t PollLimit = 1000000u;

    explicit LocalApic(uintptr_t base) noexcept : base_(base) {}

    bool valid(uint32_t expected_id) const noexcept {
        if (!base_ || (base_ & 0xfffULL) || expected_id >= 255u) return false;
        uint32_t low = 0, high = 0;
        asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0x1bu));
        const uint64_t msr = (uint64_t(high) << 32) | low;
        if (!(msr & (1ULL << 11)) || (msr & (1ULL << 10))) return false;
        if ((msr & 0x000FFFFFFFFFF000ULL) != base_) return false;
        const uint32_t identity = read(Id);
        const uint32_t version = read(Version);
        return identity != UINT32_MAX && (identity >> 24) == expected_id &&
               version != UINT32_MAX && (version & 0xffu) >= 0x10u &&
               ((version >> 16) & 0xffu) >= 5u;
    }

    // AP only, IF=0, private exception protection already active.
    // No legacy interrupt sources are enabled by this operation.
    bool prepare_receiver(uint32_t expected_id) const noexcept {
        if (!valid(expected_id)) return false;
        uintptr_t flags = 0;
        asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
        if (flags & (1u << 9)) return false;
        const uint32_t offsets[] = {0x320, 0x330, 0x340, 0x350, 0x360, 0x370};
        for (uint32_t offset : offsets) {
            const uint32_t value = read(offset);
            if (value == UINT32_MAX) return false;
            write(offset, value | LvtMask);
            const uint32_t observed = read(offset);
            if (observed == UINT32_MAX || !(observed & LvtMask)) return false;
        }
        if (((read(Version) >> 16) & 0xffu) >= 6u) {
            const uint32_t value = read(0x2f0);
            if (value == UINT32_MAX) return false;
            write(0x2f0, value | LvtMask);
            const uint32_t observed = read(0x2f0);
            if (observed == UINT32_MAX || !(observed & LvtMask)) return false;
        }
        write(0x380, 0);
        if (read(0x380) != 0 || read(0x390) != 0) return false;
        if (!queues_empty()) return false;
        const uint32_t svr = read(Svr);
        if (svr == UINT32_MAX) return false;
        write(Tpr, 0);
        write(Svr, (svr & ~0x11ffu) | 0x1ffu);
        const uint32_t tpr_value = read(Tpr);
        const uint32_t svr_value = read(Svr);
        return tpr_value != UINT32_MAX && !(tpr_value & 0xffu) &&
               svr_value != UINT32_MAX && (svr_value & 0x11ffu) == 0x1ffu &&
               queues_empty();
    }

    bool in_service(uint32_t vector) const noexcept {
        if (!RuntimeIpi::valid_vector(vector)) return false;
        const uint32_t observed = read(Isr + (vector / 32u) * 0x10u);
        return observed != UINT32_MAX && (observed & (1u << (vector % 32u)));
    }

    // Caller must be the genuine dedicated interrupt handler.
    // IF stays clear. No EOI is sent for an unverified interrupt.
    bool acknowledge(uint32_t vector) const noexcept {
        if (!in_service(vector)) return false;
        write(Eoi, 0);
        const uint32_t observed = read(Isr + (vector / 32u) * 0x10u);
        return observed != UINT32_MAX && !(observed & (1u << (vector % 32u)));
    }

    // BSP-only directed fixed-delivery IPI. Serialize ICR high/low writes
    // with local interrupt exclusion. No wait for a remote acknowledgment
    // in this section; restore IF before the actual handshake wait.
    bool send(uint32_t sender, uint32_t receiver, uint32_t receiver_index,
              uint32_t vector, uint32_t ready_mask) const noexcept {
        RuntimeIpi::Command command{};
        if (!valid(sender) || !RuntimeIpi::encode(sender, receiver,
            receiver_index, vector, ready_mask, command)) return false;
        const auto flags = X86::save_and_disable_interrupts();
        bool ok = wait_idle();
        if (ok) {
            write(RuntimeIpi::IcrHigh, command.high);
            const uint32_t observed = read(RuntimeIpi::IcrHigh);
            ok = observed != UINT32_MAX && (observed & 0xff000000u) == command.high;
        }
        if (ok) {
            write(RuntimeIpi::IcrLow, command.low);
            ok = wait_idle();
        }
        X86::restore_interrupts(flags);
        return ok;
    }
private:
    uint32_t read(uint32_t offset) const noexcept {
        return *reinterpret_cast<const volatile uint32_t*>(base_ + offset);
    }
    void write(uint32_t offset, uint32_t value) const noexcept {
        *reinterpret_cast<volatile uint32_t*>(base_ + offset) = value;
        (void)read(Id);
    }
    bool queues_empty() const noexcept {
        for (uint32_t index = 0; index < 8; ++index) {
            if (read(Isr + index * 0x10u) || read(Irr + index * 0x10u)) return false;
        }
        return true;
    }
    bool wait_idle() const noexcept {
        for (uint32_t spin = 0; spin < PollLimit; ++spin) {
            const uint32_t value = read(RuntimeIpi::IcrLow);
            if (value == UINT32_MAX) return false;
            if (RuntimeIpi::delivery_idle(value)) return true;
            Sync::cpu_relax();
        }
        return false;
    }
    uintptr_t base_;
};

}
#endif
