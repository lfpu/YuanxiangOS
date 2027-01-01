#if defined(__x86_64__)
#include "../platform/device_irq.h"
#include "../platform/clock.h"
#include "../platform/irq.h"
#include "../arch/x86/interrupt_state.h"
#include "idle_accounting.h"
#include "idle_policy.h"
#include "wake_deadline.h"
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
#include "idle_one_shot_fixture.h"
#endif
#include "../services/logging_service.h"
#include "../boot/boot_info.h"
#include "../services/service_manager.h"
#include "../services/watchdog_service.h"
#if defined(YUANXIANGOS_WATCHDOG_FAULT_FIXTURE)
#include "../services/watchdog_probe.h"
#endif
#include "../services/serial_management.h"
#include "../platform/clock_source.h"
#include "../storage/virtio_blk.h"
#include "../storage/partition_probe.h"
#include "../storage/fat32_probe.h"
#include "../storage/storage_manager.h"
#endif
#if defined(YUANXIANGOS_UPDATE_FIXTURE)
#include "update_fixture.h"
#endif
#if defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
#include "update_execution_fixture.h"
#elif defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#include "update_storage_fixture.h"
#endif
#include "system_runtime.h"
#include "runtime_probe.h"
#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE)
#include "../platform/pci_change_probe.h"
#endif
#if defined(YUANXIANGOS_CLOCK_EVENT_FAULT_FIXTURE)
#include "../platform/apic_timer.h"
#endif
#if defined(YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE)
#include "../platform/clock_source.h"
#endif
#include "../storage/block_probe.h"
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
#include "../storage/block_write_probe.h"
#include "../storage/persistent_probe.h"
#endif
#include "../process/process.h"
#include "../process/execution_manager.h"
#include "../process/foreground_execution.h"
#if defined(YUANXIANGOS_TLS_RUNTIME_PROBE)
#include "tls_probe_runner.h"
#endif
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#include "web_management_fixture.h"
#endif
#include "../net/ipv4.h"
#include "../port.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "../net/lwip_port/adapter.h"
#if defined(YUANXIANGOS_LWIP_USER_PROBE)
#include "../net/lwip_port/probe_runner.h"
#endif
#endif

namespace YuanxiangOS::Runtime {
namespace {
void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt < 10000u; ++attempt) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<unsigned char>(*text));
                break;
            }
        }
        ++text;
    }
}

#if defined(__x86_64__)
IdleAccounting idle_accounting;
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
IdleOneShotFixture idle_one_shot;
#endif

struct WakeObservations {
    uint64_t samples=0;
    uint64_t immediate=0;
    uint64_t incomplete=0;
    uint64_t minimum_ns=UINT64_MAX;
    uint64_t maximum_ns=0;
    uint32_t limiting_sources=0;
};
WakeObservations wake_observations{};

WakeDeadline::Plan collect_wake_plan(const Process::Manager::WakeInfo& wake,
                                    bool valid,bool presentation,
                                    uint64_t maintenance_ms) {
    WakeDeadline deadlines;
    const uint64_t now=Platform::ClockSource::nanoseconds();
    if (valid) {
        if (wake.notified || wake.transitional)
            deadlines.constrain(WakeSource::ProcessWait,0);
        else if (wake.has_deadline)
            deadlines.constrain(WakeSource::ProcessWait,
                                WakeDeadline::tick_deadline(wake.remaining_ticks));
        else deadlines.no_deadline(WakeSource::ProcessWait);
    }
#if defined(YUANXIANGOS_USE_LWIP)
    deadlines.constrain(WakeSource::Network,Net::Lwip::wake_delay_ns(now));
#else
    deadlines.require_polling(WakeSource::Network);
#endif
    deadlines.constrain(WakeSource::Storage,Storage::VirtioBlk::read_wake_delay_ns(now));
    if (Services::SerialManagement::enabled())
        deadlines.require_polling(WakeSource::Serial);
    else deadlines.no_deadline(WakeSource::Serial);
    if (presentation) deadlines.require_polling(WakeSource::Presentation);
    else deadlines.no_deadline(WakeSource::Presentation);
    const auto persistence=Services::Logging::persistence_statistics();
    if (persistence.bound && !persistence.failed)
        deadlines.require_polling(WakeSource::Logging);
    else deadlines.no_deadline(WakeSource::Logging);
    if (now!=UINT64_MAX && maintenance_ms<=UINT64_MAX/1000000ULL)
        deadlines.constrain(WakeSource::Maintenance,
            WakeDeadline::remaining(maintenance_ms*1000000ULL,now,1000000000ULL));
    else deadlines.constrain(WakeSource::Maintenance,0);
    // Preserve existing independent reference and watchdog delivery.
    deadlines.require_polling(WakeSource::Watchdog);
    deadlines.require_polling(WakeSource::ClockReference);
    if (now==UINT64_MAX) deadlines.constrain(WakeSource::ClockReference,0);
    return deadlines.plan();
}

void observe_wake_plan(const WakeDeadline::Plan& plan) {
    auto& stats=wake_observations;
    if (stats.samples!=UINT64_MAX) ++stats.samples;
    if (plan.immediate && stats.immediate!=UINT64_MAX) ++stats.immediate;
    if (!plan.complete && stats.incomplete!=UINT64_MAX) ++stats.incomplete;
    if (plan.delay_ns<stats.minimum_ns) stats.minimum_ns=plan.delay_ns;
    if (plan.delay_ns>stats.maximum_ns) stats.maximum_ns=plan.delay_ns;
    stats.limiting_sources|=plan.limiting_sources;
}

// Retain periodic wakeups until every polling service has an explicit
// deadline and a verified interrupt-driven alternative.
void idle_periodic(uint64_t observed_tick,bool presentation,uint64_t maintenance_ms) {
    const auto flags=X86::save_and_disable_interrupts();
    constexpr uintptr_t InterruptEnable=1u<<9;
    Process::Manager::WakeInfo wake{};
    const bool valid=Process::Manager::inspect_wake_info(wake);
    // Observe the real service constraints under local IRQ exclusion.
    // Do not treat conservative rounding to zero as actual runnable work:
    // the periodic backend remains responsible for hardware wakeup.
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
    const uint64_t plan_sample_ns=Platform::ClockSource::nanoseconds();
#endif
    const auto plan=collect_wake_plan(wake,valid,presentation,maintenance_ms);
    observe_wake_plan(plan);
    const bool immediate=wake.notified || wake.transitional ||
        (wake.has_deadline && !wake.remaining_ticks);
    const auto decision=decide_idle({
        (flags&InterruptEnable)!=0,
        Platform::Clock::ready() && Platform::IrqController::enabled(Platform::IrqController::Timer),
        valid,immediate,observed_tick,Platform::Clock::ticks64()
    });
    if (decision!=IdleDecision::HaltPeriodic) {
        idle_accounting.defer();
        X86::restore_interrupts(flags);
        asm volatile("pause" ::: "memory");
        return;
    }
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
    const bool armed=idle_one_shot.arm(plan,plan_sample_ns);
#endif
    const bool measured=idle_accounting.enter(Platform::ClockSource::nanoseconds());
    // STI inhibits maskable interrupt delivery until after the following
    // instruction. A pending IRQ therefore wakes HLT instead of being lost
    // between the final metadata check and the sleep instruction.
    asm volatile("sti; hlt; cli" ::: "memory", "cc");
    if (measured) idle_accounting.leave(Platform::ClockSource::nanoseconds());
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
    if (armed) idle_one_shot.finish();
#endif
    X86::restore_interrupts(flags);
}

void idle_log_number(uint64_t value) {
    char digits[21];
    unsigned pos=sizeof(digits)-1;
    digits[pos]=0;
    do {
        digits[--pos]=static_cast<char>('0'+value%10u);
        value/=10u;
    } while (value);
    log(digits+pos);
}

void report_idle_snapshot() {
    const auto snapshot=idle_accounting.snapshot(Platform::ClockSource::nanoseconds());
    log("[IDLE] entries="); idle_log_number(snapshot.entries);
    log(" returns="); idle_log_number(snapshot.returns);
    log(" elapsed_ns="); idle_log_number(snapshot.elapsed_ns);
    log(" idle_ns="); idle_log_number(snapshot.idle_ns);
    log(" max_idle_ns="); idle_log_number(snapshot.maximum_idle_ns);
    log(" invalid="); idle_log_number(snapshot.invalid_samples);
    log(" deferred="); idle_log_number(snapshot.deferred_entries);
    log("\r\n");
    const auto& wake=wake_observations;
    log("[WAKE-PLAN] samples="); idle_log_number(wake.samples);
    log(" immediate="); idle_log_number(wake.immediate);
    log(" incomplete="); idle_log_number(wake.incomplete);
    log(" min_ns="); idle_log_number(wake.samples ? wake.minimum_ns : 0);
    log(" max_ns="); idle_log_number(wake.maximum_ns);
    log(" limiting_mask="); idle_log_number(wake.limiting_sources);
    log("\r\n");
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
    const auto& shot=idle_one_shot;
    log("[IDLE-ONE-SHOT] armed="); idle_log_number(shot.armed);
    log(" delivered="); idle_log_number(shot.delivered);
    log(" interrupted="); idle_log_number(shot.interrupted);
    log(" rejected="); idle_log_number(shot.rejected);
    log(" invalid="); idle_log_number(shot.invalid);
    log(" periodic="); idle_log_number(shot.periodic);
    log(" disabled="); idle_log_number(shot.disabled ? 1 : 0);
    log("\r\n");
#endif
}
#endif
}

#if defined(__x86_64__)
PresentationLoad presentation_load() {
    const uint64_t now=Platform::ClockSource::nanoseconds();
    const auto snapshot=idle_accounting.snapshot(now);
    return {snapshot.elapsed_ns,snapshot.idle_ns,snapshot.invalid_samples,
        now!=UINT64_MAX && !snapshot.active && snapshot.idle_ns<=snapshot.elapsed_ns};
}
#endif

[[noreturn]] void run(PresentationStep presentation) {
    if (presentation) {
        Process::Manager::enable_interactive_scheduling();
        log("[INPUT] Interactive scheduling ACTIVE\r\n");
    }
    log(presentation ? "[RUNTIME] READY DESKTOP\r\n" : "[RUNTIME] READY HEADLESS\r\n");
#if defined(__x86_64__)
    Services::Logging::record(UserABI::Log::Level::Info,
        UserABI::Log::Source::Runtime, UserABI::Log::Event::RuntimeReady,
        presentation ? 1u : 0u);
#endif
#if defined(YUANXIANGOS_CLOCK_EVENT_FAULT_FIXTURE)
    Platform::ApicTimer::fault_test_run();
#endif
#if defined(YUANXIANGOS_WATCHDOG_FAULT_FIXTURE)
    if (Services::Watchdog::Fixture::requested()) {
        const bool passed = Services::Watchdog::Fixture::run();
        log(passed ? "[WATCHDOG-FAULT] RECOVERY AND COUNTERS PASS\r\n" : "[WATCHDOG-FAULT] TEST FAILED\r\n");
    } else {
        log("[WATCHDOG-FAULT] BOOT AUTHORIZATION REJECTED\r\n");
    }
#endif
#if defined(YUANXIANGOS_UPDATE_FIXTURE)
    UpdateFixture::run();
#endif
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE) && !defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
    UpdateStorageFixture::run();
#endif
    Storage::Probe::run();
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
    if (!Storage::PersistentProbe::run_if_requested())
        Storage::BlockWriteProbe::run();
#endif
#if defined(__x86_64__)
    Storage::PartitionProbe::run();
    Storage::Fat32Probe::run();
#endif
    Probe::initialize();
#if defined(__x86_64__)
    Services::SerialManagement::initialize();
#endif
#if defined(__x86_64__)
    constexpr uint64_t DeviceMaintenanceIntervalMs = 1000;
    uint64_t last_device_maintenance = Platform::ClockSource::milliseconds();
    const uint64_t idle_report_start=Platform::ClockSource::nanoseconds();
    idle_accounting.reset(idle_report_start);
    wake_observations={};
#if defined(YUANXIANGOS_IDLE_ONE_SHOT_FIXTURE)
    const auto* boot=Boot::info();
    const char* command_line=boot && (boot->flags&(1u<<2)) && boot->cmdline ?
        reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
    const bool shot_authorized=idle_one_shot.initialize(command_line);
    log(shot_authorized ? "[IDLE-ONE-SHOT-FIXTURE] AUTHORIZED PIT RETAINED\r\n" :
        "[IDLE-ONE-SHOT-FIXTURE] AUTHORIZATION REJECTED; PERIODIC RETAINED\r\n");
#endif
    bool idle_reported=false;
#endif
    for (;;) {
        // A fresh device IRQ budget requires actual main-context progress.
#if defined(__x86_64__)
        const uint64_t observed_tick=Platform::Clock::ticks64();
        Services::Watchdog::checkpoint();
        Storage::VirtioBlk::service_read_completion();
        Platform::DeviceIrq::service_checkpoint();
        // Reconcile the existing block controller, not the entire PCI bus.
        // Reuse existing runtime wakeups; never add a periodic interrupt.
        const uint64_t maintenance_now = Platform::ClockSource::milliseconds();
        if (maintenance_now - last_device_maintenance >= DeviceMaintenanceIntervalMs) {
            last_device_maintenance = maintenance_now;
            Storage::VirtioBlk::service_presence();
            Storage::StorageManager::refresh();
        }
#endif
#if defined(__x86_64__)
        Services::Manager::poll();
#elif defined(YUANXIANGOS_USE_LWIP)
        Net::Lwip::poll();
#else
        Net::IPv4::poll();
#endif
#if defined(YUANXIANGOS_USE_LWIP)
        Process::Manager::service_network_waiters();
#if defined(YUANXIANGOS_LWIP_USER_PROBE)
        Net::Lwip::poll_network_probe();
#endif
#endif
#if defined(__x86_64__)
        Services::SerialManagement::poll();
#endif
        Probe::poll();
#if defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
        UpdateExecutionFixture::poll();
#endif
#if defined(YUANXIANGOS_TLS_RUNTIME_PROBE)
        TLSProbe::poll();
#endif
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
    WebManagementFixture::poll();
#endif
#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE)
        if (Probe::passed()) Platform::PCIChangeProbe::poll();
        if (Platform::PCIChangeProbe::blocks_user_dispatch()) {
            asm volatile("hlt" ::: "memory");
            continue;
        }
#endif
#if defined(YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE)
    Platform::ClockSource::fault_test_poll();
#endif
        if (presentation) presentation();
        // Retain and retry cancelled execution transactions independently
        // of GUI windows and service presentation objects.
        Process::ExecutionManager::poll();
        Process::Foreground::poll();
        // Preserve one bounded user quantum per iteration.
        if (!Process::Manager::dispatch_one()) {
#if defined(__x86_64__)
            idle_periodic(observed_tick,presentation!=nullptr,last_device_maintenance);
#else
            asm volatile("hlt" ::: "memory");
#endif
        }
#if defined(__x86_64__)
        // One bounded diagnostic report, only after explicit runtime probe
        // authorization and successful background process execution.
        if (!idle_reported && Probe::passed()) {
            const uint64_t now=Platform::ClockSource::nanoseconds();
            if (now!=UINT64_MAX && now>=idle_report_start &&
                now-idle_report_start>=1000000000ULL) {
                report_idle_snapshot();
                idle_reported=true;
            }
        }
#endif
    }
}
}
