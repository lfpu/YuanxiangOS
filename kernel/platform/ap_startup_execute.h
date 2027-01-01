#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_EXECUTE_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_EXECUTE_H

#if !defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
#error AP execution is restricted to the acceptance kernel
#endif

#include "ap_startup_publish.h"
#include "ap_startup_sequence.h"
#include "apic_irq.h"
#include "clock.h"
#include "../port.h"

namespace YuanxiangOS::Platform::ApStartup::Execution {

inline void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

// BSP-only diagnostic controls. Timeout injection withholds the actual
// SIPI while preserving the real INIT and real PIT-driven wait path.
inline bool timeout_fixture = false;
inline bool sipi_withheld = false;
inline uint64_t timeout_elapsed_ticks = 0;

inline uint32_t stage() {
    return Publication::published ? load_stage(*Publication::context()) : 0;
}

inline bool send(Ipi::Kind kind) {
    if (!Publication::ready() || !Publication::delivery_attempted ||
        stage() != static_cast<uint32_t>(StartupStage::Armed)) return false;
    const bool startup = kind == Ipi::Kind::Sipi;
    if (startup && timeout_fixture) {
        if (sipi_withheld) return false;
        sipi_withheld = true;
        log("[AP-TIMEOUT] SIPI WITHHELD BY FIXTURE\r\n");
        return true;
    }
    if (!ApicIrq::send_startup_message(Publication::context()->apic_id, startup)) return false;
    log(startup ? "[AP-EXECUTE] SIPI SENT\r\n" : "[AP-EXECUTE] INIT SENT\r\n");
    return true;
}

inline bool delay(uint32_t ticks) {
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t i = 0; i < Ipi::PollLimit; ++i) {
        if (stage() == static_cast<uint32_t>(StartupStage::Failed)) return false;
        if (Ipi::elapsed(start, ApicIrq::delivered(0), ticks)) return true;
        asm volatile("pause" ::: "memory");
    }
    return false;
}

inline bool wait_parked(uint32_t ticks) {
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t i = 0; i < Ipi::PollLimit; ++i) {
        const uint32_t observed = stage();
        if (observed == static_cast<uint32_t>(StartupStage::Parked)) return true;
        if (observed == static_cast<uint32_t>(StartupStage::Failed)) return false;
        const uint64_t now = ApicIrq::delivered(0);
        if (Ipi::elapsed(start, now, ticks)) {
            timeout_elapsed_ticks = now - start;
            return false;
        }
        asm volatile("pause" ::: "memory");
    }
    return false;
}

enum class Result : uint8_t { Denied, Parked, Failed };

// Must execute after BSP APIC/PIT verification, before normal scheduling.
inline Result run(bool authorized, bool inject_timeout = false) {
    if (!authorized || Publication::attempted || Publication::delivery_attempted ||
        !ApicIrq::active() || !ApicIrq::enabled(0) || !Clock::ready()) return Result::Denied;
    uint64_t flags = 0;
    asm volatile("pushfq; popq %0" : "=r"(flags));
    if (!(flags & (1ULL << 9))) return Result::Denied;
    timeout_fixture = inject_timeout;
    const auto memory_before = Memory::PhysicalMemory::stats();
    if (!Publication::prepare_and_publish(true)) {
        log("[AP-EXECUTE] PUBLICATION FAILED\r\n");
        return Result::Failed;
    }
    log("[AP-EXECUTE] STARTUP RESOURCES PUBLISHED\r\n");
    const uint32_t logical_id = Publication::context()->logical_id;
    const uint32_t apic_id = Publication::context()->apic_id;
    if (!CpuTopology::begin_ap_startup(logical_id, apic_id)) {
        log("[AP-EXECUTE] CPU STATE REJECTED; RESOURCES RETAINED\r\n");
        return Result::Failed;
    }
    Publication::delivery_attempted = true;
    const StartupOperations operations{send, delay, wait_parked, stage};
    const auto result = run_sequence(operations, Publication::ready());
    if (result != SequenceResult::Parked ||
        Publication::context()->observed_apic_id != Publication::context()->apic_id) {
        // Do not modify the context or release memory after uncertain delivery.
        // Keep resource metadata immutable too: a late AP may still read it.
        char diagnostic[] = "[AP-EXECUTE] FAILURE RESULT=0 STAGE=00000000\r\n";
        constexpr char hex[] = "0123456789ABCDEF";
        const uint32_t observed = stage();
        diagnostic[(sizeof("[AP-EXECUTE] FAILURE RESULT=") - 1)] = hex[static_cast<uint8_t>(result) & 0xfu];
        for (uint32_t i = 0; i < 8; ++i)
            diagnostic[(sizeof("[AP-EXECUTE] FAILURE RESULT=0 STAGE=") - 1) + i] = hex[(observed >> (28u - 4u * i)) & 0xfu];
        log(diagnostic);
        if (!CpuTopology::mark_ap_startup_uncertain(logical_id, apic_id))
            log("[AP-EXECUTE] CPU STATE RECORD FAILED\r\n");
        log("[AP-EXECUTE] STARTUP FAILED; RESOURCES RETAINED\r\n");
        if (timeout_fixture) {
            const auto memory_after = Memory::PhysicalMemory::stats();
            const auto& resource = Preparation::launch_resources.cpu;
            const auto* target = CpuTopology::runtime_table().get(logical_id);
            const bool retained = Publication::ready() &&
                FixturePage::dedicated_claim.state() == ClaimState::Published &&
                resource.state() == CpuRuntime::ResourceState::Published &&
                resource.base() != 0 && target &&
                target->state == CpuRuntime::State::StartupUncertain &&
                !FixturePage::dedicated_claim.release_unpublished() &&
                !Preparation::launch_resources.cpu.release_unstarted(Preparation::stack_ops) &&
                memory_after.allocated_pages == memory_before.allocated_pages + CpuRuntime::PrivateStackPages &&
                memory_after.free_pages + CpuRuntime::PrivateStackPages == memory_before.free_pages &&
                memory_after.reserved_pages == memory_before.reserved_pages &&
                memory_after.total_pages == memory_before.total_pages;
            const bool timeout_ok = result == SequenceResult::HandshakeFailed &&
                sipi_withheld && timeout_elapsed_ticks >= Ipi::HandshakeTimeoutTicks &&
                stage() == static_cast<uint32_t>(StartupStage::Armed) &&
                Publication::context()->observed_apic_id == UINT32_MAX && retained &&
                CpuTopology::runtime_table().online_count() == 1;
            log(timeout_ok ? "[AP-TIMEOUT] REAL PIT DEADLINE AND RESOURCE RETENTION PASS\r\n" :
                             "[AP-TIMEOUT] TEST FAILED\r\n");
        }
        return Result::Failed;
    }
    if (!CpuTopology::confirm_ap_parked(logical_id, apic_id)) {
        CpuTopology::mark_ap_startup_uncertain(logical_id, apic_id);
        log("[AP-EXECUTE] CPU STATE RECORD FAILED; RESOURCES RETAINED\r\n");
        return Result::Failed;
    }
    log("[AP-EXECUTE] PRIVATE DESCRIPTORS VERIFIED; AP PARKED\r\n");
    return Result::Parked;
}

}
#endif
