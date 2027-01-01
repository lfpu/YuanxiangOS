#ifndef YUANXIANGOS_PLATFORM_SMP_LOCAL_TIMER_H
#define YUANXIANGOS_PLATFORM_SMP_LOCAL_TIMER_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error AP local timer is acceptance-only
#endif

#include "smp_timer_contract.h"
#include "smp_local_apic.h"
#include "cpu_local_access64.h"

namespace YuanxiangOS::Platform::SmpFixture {
namespace T = SmpTimerContract;
namespace E = ApicTimerEncoding;

// Owner-only one-shot timer. No BSP clock accounting, IOAPIC routing,
// periodic delivery or arbitrary interrupt acknowledgment is permitted.
class LocalTimer {
public:
    LocalTimer() noexcept = default;
    LocalTimer(const LocalTimer&) = delete;
    LocalTimer& operator=(const LocalTimer&) = delete;

    bool acquire(uintptr_t base,uint32_t apic_id) noexcept {
        if (base_ || !LocalApic(base).valid(apic_id)) return false;
        const auto identity=CpuLocal::current_identity();
        if (!identity.valid || identity.id!=apic_id || !interrupts_disabled()) return false;
        base_=base;
        apic_id_=apic_id;
        original_=snapshot();
        if (!T::eligible(original_) || !queues_empty()) return false;
        const uint32_t svr=read(LocalApic::Svr);
        if ((svr & 0x11ffu)!=0x1ffu || (read(LocalApic::Tpr)&0xffu)) return false;
        write(E::LvtTimer,T::Masked);
        write(E::InitialCount,0);
        write(E::DivideConfig,T::Divisor);
        acquired_=T::stopped(snapshot()) && queues_empty();
        return acquired_;
    }

    bool arm() noexcept {
        if (!owner() || !acquired_ || armed_ || !T::stopped(snapshot()) || !queues_empty()) return false;
        write(E::LvtTimer,T::Armed);
        armed_=true;
        write(E::InitialCount,T::InitialCount);
        return T::armed(snapshot());
    }

    // Actual hardware ISR evidence is mandatory before issuing EOI.
    bool acknowledge() noexcept {
        if (!owner() || !acquired_ || !armed_ || !in_service() ||
            read(E::CurrentCount)!=0) return false;
        write(E::LvtTimer,T::Masked);
        write(E::InitialCount,0);
        if (!T::stopped(snapshot())) return false;
        write(LocalApic::Eoi,0);
        if (!queues_empty()) return false;
        armed_=false;
        ++deliveries_;
        return true;
    }

    bool release() noexcept {
        if (!owner() || !acquired_ || armed_ || !T::stopped(snapshot()) || !queues_empty()) return false;
        write(E::DivideConfig,original_.divide);
        write(E::LvtTimer,original_.lvt & E::LvtWritable);
        if (!T::restored(original_,snapshot()) || !queues_empty()) return false;
        acquired_=false;
        return true;
    }

    // Failure does not prove quiescence. Pending interrupts are never
    // acknowledged synthetically; the caller must retain all resources.
    bool mask_after_failure() noexcept {
        if (!owner()) return false;
        write(E::LvtTimer,T::Masked);
        write(E::InitialCount,0);
        return E::lvt_matches(T::Masked,read(E::LvtTimer)) &&
               !read(E::InitialCount) && !read(E::CurrentCount);
    }
    uint32_t deliveries() const noexcept { return deliveries_; }
    bool acquired() const noexcept { return acquired_; }
    bool armed() const noexcept { return armed_; }
private:
    using Snapshot=SmpTimerContract::Snapshot;
    static bool interrupts_disabled() noexcept {
        uint64_t flags=0;
        asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
        return !(flags & 0x200u);
    }
    bool owner() const noexcept {
        const auto identity=CpuLocal::current_identity();
        return base_ && identity.valid && identity.id==apic_id_ && interrupts_disabled();
    }
    uint32_t read(uint32_t offset) const noexcept {
        return *reinterpret_cast<const volatile uint32_t*>(base_+offset);
    }
    void write(uint32_t offset,uint32_t value) const noexcept {
        *reinterpret_cast<volatile uint32_t*>(base_+offset)=value;
        (void)read(LocalApic::Id);
    }
    Snapshot snapshot() const noexcept {
        return {read(ApicTimerEncoding::LvtTimer),read(ApicTimerEncoding::DivideConfig),
                read(ApicTimerEncoding::InitialCount),read(ApicTimerEncoding::CurrentCount)};
    }
    bool in_service() const noexcept {
        constexpr uint32_t vector=SmpTimerContract::Vector;
        const uint32_t value=read(LocalApic::Isr+(vector/32u)*0x10u);
        return value!=UINT32_MAX && (value & (1u<<(vector%32u)));
    }
    bool queues_empty() const noexcept {
        for (uint32_t i=0;i<8;++i)
            if (read(LocalApic::Isr+i*0x10u) || read(LocalApic::Irr+i*0x10u)) return false;
        return true;
    }
    uintptr_t base_=0;
    uint32_t apic_id_=0;
    Snapshot original_{};
    uint32_t deliveries_=0;
    bool acquired_=false;
    bool armed_=false;
};

}
#endif
