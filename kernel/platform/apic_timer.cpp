#include "apic_timer.h"
#include "apic_timer_encoding.h"
#include "apic_irq.h"
#include "apic_probe.h"
#include "clock_event.h"
#include "clock_source.h"
#include "clock_event_mode.h"
#include "apic_timer_ownership.h"
#include "apic_one_shot_probe.h"
#include "../boot/boot_info.h"
#include "../arch/x86/interrupt_state.h"
#include "../port.h"
#if defined(YUANXIANGOS_CLOCK_EVENT_FAULT_FIXTURE)
#include "../process/process.h"
#endif

namespace YuanxiangOS::Platform::ApicTimer {
namespace {
Status current_status = Status::Uninitialized;
uint64_t watchdog_last_lapic = 0;
uint32_t watchdog_stalled_pit_ticks = 0;
Info discovered = {};
namespace Encoding = ApicTimerEncoding;

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

void hex(uint32_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[11] = {'0', 'x'};
    for (unsigned i = 0; i < 8; ++i)
        text[i + 2] = digits[(value >> (28u - 4u * i)) & 15u];
    log(text);
}

bool calibrate(Info& result) {
    constexpr uint32_t Divisor = 16;
    constexpr uint64_t SampleNs = 100000000ULL;
    constexpr uint32_t PollLimit = 50000000u;
    if (ClockSource::backend() != ClockSource::Backend::Hpet ||
        !ApicIrq::timer_owned() || !ApicIrq::enabled(0)) return false;
    if (!ApicIrq::start_timer_calibration(Divisor)) return false;
    uint32_t first = 0, last = 0;
    uint64_t start = 0, now = 0;
    const auto initial_flags = X86::save_and_disable_interrupts();
    start = ClockSource::nanoseconds();
    bool valid = ApicIrq::read_timer_register(Encoding::CurrentCount, first) && first != 0;
    const uint64_t pit_start = Clock::ticks64();
    X86::restore_interrupts(initial_flags);
    last = first;
    now = start;
    for (uint32_t poll = 0; valid && poll < PollLimit; ++poll) {
        const auto flags = X86::save_and_disable_interrupts();
        uint32_t count = 0;
        const uint64_t sample = ClockSource::nanoseconds();
        const bool captured = ApicIrq::read_timer_register(Encoding::CurrentCount, count);
        X86::restore_interrupts(flags);
        if (!captured || !count || count > last || sample < now ||
            sample == UINT64_MAX || ClockSource::backend() != ClockSource::Backend::Hpet) {
            valid = false;
            break;
        }
        last = count;
        now = sample;
        if (now - start >= SampleNs) break;
        asm volatile("pause" ::: "memory");
    }
    const uint64_t pit_ticks = Clock::ticks64() - pit_start;
    if (!ApicIrq::stop_timer_calibration()) return false;
    if (!valid || now - start < SampleNs || now - start > SampleNs * 2 ||
        first <= last || pit_ticks < 5 || pit_ticks > 40 ||
        ClockSource::backend() != ClockSource::Backend::Hpet) return false;
    const uint64_t counts = static_cast<uint64_t>(first) - last;
    const uint32_t periodic = Encoding::periodic_count(counts, now - start, ClockEvent::Frequency);
    if (!periodic) return false;
    result.calibration_divisor = Divisor;
    result.periodic_initial_count = periodic;
    result.calibration_elapsed_ns = now - start;
    result.calibration_elapsed_counts = counts;
    return true;
}
bool verify_periodic_delivery(const Info& calibration) {
    constexpr uint64_t SampleNs = 300000000ULL;
    constexpr uint32_t PollLimit = 62500u;
    if (ClockSource::backend() != ClockSource::Backend::Hpet ||
        ClockEvent::backend() != ClockEvent::Backend::Pit ||
        !ApicIrq::enabled(0)) return false;
    const auto initial_flags = X86::save_and_disable_interrupts();
    const uint64_t start = ClockSource::nanoseconds();
    const uint64_t ticks_start = Clock::ticks64();
    const uint64_t pit_start = ApicIrq::delivered(0);
    const bool started = ApicIrq::start_timer_periodic_probe(calibration.calibration_divisor,
                                                       calibration.periodic_initial_count);
    X86::restore_interrupts(initial_flags);
    if (!started) return false;
    uint64_t elapsed = 0, lapic_ticks = 0, scheduler_ticks = 0, pit_ticks = 0;
    bool valid = true;
    for (uint32_t poll = 0; poll < PollLimit; ++poll) {
        const auto flags = X86::save_and_disable_interrupts();
        const uint64_t now = ClockSource::nanoseconds();
        lapic_ticks = ApicIrq::timer_delivered();
        scheduler_ticks = Clock::ticks64() - ticks_start;
        pit_ticks = ApicIrq::delivered(0) - pit_start;
        X86::restore_interrupts(flags);
        if (now < start || now == UINT64_MAX ||
            ClockSource::backend() != ClockSource::Backend::Hpet ||
            ClockEvent::backend() != ClockEvent::Backend::Pit ||
            scheduler_ticks != pit_ticks) {
            valid = false;
            break;
        }
        elapsed = now - start;
        if (elapsed >= SampleNs) break;
        // Reduce interrupt-disabled sampling frequency without relying on
        // HLT or either timer to guarantee termination. Both sources remain
        // enabled during this bounded interruptible polling interval.
        for (uint32_t spin = 0; spin < 4096u; ++spin)
            asm volatile("pause" ::: "memory");
    }
    // Always mask and stop the probe, including failure paths.
    if (!ApicIrq::stop_timer_periodic_probe()) return false;
    log("[APIC-TIMER] PROBE ELAPSED NS="); hex(static_cast<uint32_t>(elapsed)); log("\r\n");
    log("[APIC-TIMER] PROBE LAPIC EVENTS="); hex(static_cast<uint32_t>(lapic_ticks)); log("\r\n");
    log("[APIC-TIMER] PROBE PIT EVENTS="); hex(static_cast<uint32_t>(pit_ticks)); log("\r\n");
    log("[APIC-TIMER] PROBE SCHEDULER TICKS="); hex(static_cast<uint32_t>(scheduler_ticks)); log("\r\n");
    if (!valid || elapsed < SampleNs || elapsed > 600000000ULL ||
        ClockSource::backend() != ClockSource::Backend::Hpet ||
        !ApicIrq::enabled(0)) return false;
    // Allow modest VM interrupt coalescing and boundary jitter, but reject
    // a stalled timer, incorrect divisor, or a second scheduler tick source.
    const uint64_t expected = elapsed / 10000000ULL;
    if (lapic_ticks + 3 < expected || lapic_ticks > expected + 3 ||
        pit_ticks + 3 < expected || pit_ticks > expected + 3 ||
        scheduler_ticks != pit_ticks) return false;
    log("[APIC-TIMER] PERIODIC PROBE SAFE STOP PASS\r\n");
    log("[APIC-TIMER] SINGLE SCHEDULER SOURCE PASS\r\n");
    log("[APIC-TIMER] PERIODIC DELIVERY AND EOI PASS\r\n");
    return true;
}

bool activate_periodic_backend(const Info& calibration) {
    constexpr uint64_t SampleNs = 300000000ULL;
    constexpr uint32_t PollLimit = 62500u;
    if (ClockSource::backend() != ClockSource::Backend::Hpet ||
        ClockEvent::backend() != ClockEvent::Backend::Pit ||
        !ApicIrq::enabled(0)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const uint64_t start = ClockSource::nanoseconds();
    const uint64_t ticks_start = Clock::ticks64();
    const uint64_t pit_start = ApicIrq::delivered(0);
    if (!ApicIrq::start_timer_periodic_probe(calibration.calibration_divisor,
                                            calibration.periodic_initial_count)) {
        X86::restore_interrupts(flags);
        return false;
    }
    // Keep PIT delivery available as an independent watchdog and rollback
    // source. ClockEvent filters it out of scheduler accounting atomically.
    ClockEvent::select_backend(ClockEvent::Backend::LocalApic);
    X86::restore_interrupts(flags);
    bool valid = false;
    uint64_t elapsed = 0, lapic = 0, pit = 0, ticks = 0;
    for (uint32_t poll = 0; poll < PollLimit; ++poll) {
        const auto sample_flags = X86::save_and_disable_interrupts();
        const uint64_t now = ClockSource::nanoseconds();
        lapic = ApicIrq::timer_delivered();
        pit = ApicIrq::delivered(0) - pit_start;
        ticks = Clock::ticks64() - ticks_start;
        const bool coherent = now >= start && now != UINT64_MAX &&
            ClockSource::backend() == ClockSource::Backend::Hpet &&
            ClockEvent::backend() == ClockEvent::Backend::LocalApic && ticks == lapic;
        X86::restore_interrupts(sample_flags);
        if (!coherent) break;
        elapsed = now - start;
        if (elapsed >= SampleNs) {
            const uint64_t expected = elapsed / 10000000ULL;
            valid = elapsed <= 600000000ULL && lapic + 3 >= expected &&
                lapic <= expected + 3 && pit + 3 >= expected && pit <= expected + 3;
            break;
        }
        for (uint32_t spin = 0; spin < 4096u; ++spin)
            asm volatile("pause" ::: "memory");
    }
    if (!valid) {
        const auto rollback_flags = X86::save_and_disable_interrupts();
        ClockEvent::select_backend(ClockEvent::Backend::Pit);
        ApicIrq::stop_timer_periodic_probe();
        X86::restore_interrupts(rollback_flags);
        log("[CLOCK-EVENT] LAPIC ACTIVATION REJECTED; PIT RESTORED\r\n");
        return false;
    }
    log("[CLOCK-EVENT] SWITCH ELAPSED NS="); hex(static_cast<uint32_t>(elapsed)); log("\r\n");
    log("[CLOCK-EVENT] SWITCH LAPIC EVENTS="); hex(static_cast<uint32_t>(lapic)); log("\r\n");
    log("[CLOCK-EVENT] SWITCH PIT EVENTS="); hex(static_cast<uint32_t>(pit)); log("\r\n");
    log("[CLOCK-EVENT] SWITCH SCHEDULER TICKS="); hex(static_cast<uint32_t>(ticks)); log("\r\n");
    log("[CLOCK-EVENT] LAPIC EXCLUSIVE SCHEDULER SOURCE PASS\r\n");
    log("[CLOCK-EVENT] LAPIC 100 HZ ACTIVE\r\n");
    log("[CLOCK-EVENT] PIT WATCHDOG ROUTE RETAINED\r\n");
    return true;
}

bool fail(Status reason, const char* message) {
    current_status = reason;
    discovered = {};
    log(message);
    log("[APIC-TIMER] PIT CLOCK EVENT RETAINED\r\n");
    return false;
}
}

bool initialize() {
    if (current_status != Status::Uninitialized)
        return current_status == Status::Ready || current_status == Status::Calibrated || current_status == Status::Active;
    const auto* local = ApicProbe::local();
    if (!ApicIrq::active() || !local || !local->hardware_enabled ||
        local->maximum_lvt < 5 || local->maximum_lvt > 6)
        return fail(Status::ControllerUnavailable, "[APIC-TIMER] CONTROLLER UNAVAILABLE\r\n");
    const auto* boot = Boot::info();
    const char* command_line = boot && (boot->flags & (1u << 2)) && boot->cmdline ?
        reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
    const auto request = ClockEvent::parse_event_request(command_line);
    if (request == ClockEvent::Request::Invalid)
        return fail(Status::UnsafeState, "[APIC-TIMER] INVALID BOOT REQUEST\r\n");
    if ((request == ClockEvent::Request::LocalApic || request == ClockEvent::Request::Calibrate) &&
        ClockSource::backend() != ClockSource::Backend::Hpet)
        return fail(Status::CalibrationFailed, "[APIC-TIMER] HPET REFERENCE REQUIRED\r\n");
    if (request == ClockEvent::Request::Calibrate || request == ClockEvent::Request::LocalApic) {
        bool acquired = false;
        // A pending legacy PIT vector may disappear after normal IRQ delivery.
        // Retry only while interrupts can be delivered, with a fixed bound.
        for (uint32_t attempt = 0; attempt < 10000u; ++attempt) {
            if (ApicIrq::acquire_timer()) { acquired = true; break; }
            asm volatile("pause" ::: "memory");
        }
        if (!acquired)
            return fail(Status::UnsafeState, "[APIC-TIMER] OWNERSHIP REQUEST REJECTED\r\n");
    }
    const auto flags = X86::save_and_disable_interrupts();
    Info snapshot = {};
    const bool captured =
        ApicIrq::read_timer_register(Encoding::LvtTimer, snapshot.original_lvt) &&
        ApicIrq::read_timer_register(Encoding::DivideConfig, snapshot.original_divide) &&
        ApicIrq::read_timer_register(Encoding::InitialCount, snapshot.original_initial_count) &&
        ApicIrq::read_timer_register(Encoding::CurrentCount, snapshot.original_current_count);
    X86::restore_interrupts(flags);
    if (!captured || snapshot.original_lvt == UINT32_MAX ||
        snapshot.original_divide == UINT32_MAX)
        return fail(Status::UnsafeState, "[APIC-TIMER] REGISTER READ REJECTED\r\n");
    log("[APIC-TIMER] LVT="); hex(snapshot.original_lvt); log("\r\n");
    log("[APIC-TIMER] DIVIDE="); hex(snapshot.original_divide); log("\r\n");
    log("[APIC-TIMER] INITIAL COUNT="); hex(snapshot.original_initial_count); log("\r\n");
    log("[APIC-TIMER] CURRENT COUNT="); hex(snapshot.original_current_count); log("\r\n");
    // Only take ownership of a stopped and masked timer in the initial backend.
    // In particular, do not overwrite an existing firmware TSC deadline timer.
    if (!(snapshot.original_lvt & Encoding::Mask) ||
        (snapshot.original_lvt & (Encoding::Periodic | Encoding::TscDeadline)) ||
        (snapshot.original_divide & ~Encoding::DivideWritable) ||
        snapshot.original_initial_count != 0 || snapshot.original_current_count != 0 ||
        ClockEvent::backend() != ClockEvent::Backend::Pit)
        return fail(Status::UnsafeState, "[APIC-TIMER] EXISTING STATE REJECTED\r\n");
    discovered = snapshot;
    current_status = Status::Ready;
    log("[APIC-TIMER] MASKED STOPPED STATE VERIFIED\r\n");
    log("[APIC-TIMER] READ ONLY DISCOVERY READY\r\n");
    if (request == ClockEvent::Request::Calibrate || request == ClockEvent::Request::LocalApic) {
        if (!calibrate(discovered))
            return fail(Status::CalibrationFailed, "[APIC-TIMER] CALIBRATION REJECTED\r\n");
        current_status = Status::Calibrated;
        log("[APIC-TIMER] CALIBRATION DIVISOR="); hex(discovered.calibration_divisor); log("\r\n");
        log("[APIC-TIMER] CALIBRATION ELAPSED NS="); hex(static_cast<uint32_t>(discovered.calibration_elapsed_ns)); log("\r\n");
        log("[APIC-TIMER] CALIBRATION ELAPSED COUNTS="); hex(static_cast<uint32_t>(discovered.calibration_elapsed_counts)); log("\r\n");
        log("[APIC-TIMER] PERIODIC INITIAL COUNT="); hex(discovered.periodic_initial_count); log("\r\n");
        log("[APIC-TIMER] CALIBRATION MASKED STOP PASS\r\n");
        log("[APIC-TIMER] HPET CALIBRATION PASS\r\n");
        if (!verify_periodic_delivery(discovered))
            return fail(Status::CalibrationFailed, "[APIC-TIMER] PERIODIC PROBE REJECTED\r\n");
        // Explicit calibration-only boot policy exercises the independent
        // single-shot event without changing scheduler ownership.
        if (request == ClockEvent::Request::Calibrate) {
            if (!ApicOneShotProbe::run(discovered))
                return fail(Status::CalibrationFailed, "[APIC-ONE-SHOT] DELIVERY OR CANCELLATION FAILED\r\n");
            log("[APIC-ONE-SHOT] FOUR EVENTS REARM CANCEL AND PIT OWNERSHIP PASS\r\n");
        }
        if (request == ClockEvent::Request::LocalApic) {
            if (!activate_periodic_backend(discovered))
                return fail(Status::CalibrationFailed, "[APIC-TIMER] ACTIVATION REJECTED\r\n");
            const auto active_flags = X86::save_and_disable_interrupts();
            watchdog_last_lapic = ApicIrq::timer_delivered();
            watchdog_stalled_pit_ticks = 0;
            current_status = Status::Active;
            X86::restore_interrupts(active_flags);
            return true;
        }
    }
    log("[APIC-TIMER] PIT CLOCK EVENT RETAINED\r\n");
    return true;
}

void on_pit_watchdog() {
    if (current_status != Status::Active ||
        ClockEvent::backend() != ClockEvent::Backend::LocalApic) return;
    // PIT IRQ delivery remains independent of LAPIC scheduler accounting.
    // This also works when a Ring 3 process never voluntarily yields.
    const uint64_t delivered = ApicIrq::timer_delivered();
    if (delivered != watchdog_last_lapic) {
        watchdog_last_lapic = delivered;
        watchdog_stalled_pit_ticks = 0;
        return;
    }
    if (++watchdog_stalled_pit_ticks < 10u) return;
    // The interrupt gate already excludes other maskable interrupts.
    // Publish PIT ownership before stopping LAPIC; a late LAPIC interrupt
    // may still require EOI but cannot contribute another scheduler tick.
    ClockEvent::select_backend(ClockEvent::Backend::Pit);
    ApicIrq::stop_timer_periodic_probe();
    watchdog_stalled_pit_ticks = 0;
    current_status = Status::CalibrationFailed;
    log("[CLOCK-EVENT] LAPIC WATCHDOG STALL; PIT RESTORED\r\n");
}

#if defined(YUANXIANGOS_CLOCK_EVENT_FAULT_FIXTURE)
void fault_test_run() {
    // This isolated acceptance kernel deliberately stops the owned LAPIC
    // timer while preserving its published scheduler ownership. The PIT
    // watchdog must restore scheduling without requiring kernel polling.
    if (current_status != Status::Active ||
        ClockEvent::backend() != ClockEvent::Backend::LocalApic ||
        !ApicIrq::enabled(0)) {
        log("[CLOCK-EVENT-FAULT] TEST FAILED: BACKEND UNAVAILABLE\r\n");
        return;
    }
    log("[CLOCK-EVENT-FAULT] TEST ARMED\r\n");
    constexpr uint8_t busy_code[] = {0xeb, 0xfe}; // Ring 3: jmp $; never yields.
    const uint32_t pid = Process::Manager::create_test_process(busy_code, sizeof(busy_code));
    if (!pid) {
        log("[CLOCK-EVENT-FAULT] TEST FAILED: PROCESS CREATE\r\n");
        return;
    }
    Process::ProcessInfo process{};
    bool valid = false;
    // First prove this same non-yielding process is preempted by LAPIC.
    for (uint32_t attempt = 0; attempt < Process::MaxProcesses * 2u; ++attempt) {
        if (!Process::Manager::dispatch_one() || !Process::Manager::inspect(pid, process)) break;
        if (process.state == Process::State::Ready &&
            process.reason == Process::StopReason::QuantumExpired && process.cpu_ticks != 0) {
            valid = true;
            break;
        }
    }
    if (valid) log("[CLOCK-EVENT-FAULT] LAPIC RING3 PREEMPTION PASS\r\n");
    const uint32_t cpu_before = process.cpu_ticks;
    uint64_t start_pit = 0, start_ticks = 0, start_ns = 0, stopped_lapic = 0;
    if (valid) {
        const auto flags = X86::save_and_disable_interrupts();
        start_pit = ApicIrq::delivered(0);
        start_ticks = Clock::ticks64();
        start_ns = ClockSource::nanoseconds();
        stopped_lapic = ApicIrq::timer_delivered();
        watchdog_last_lapic = stopped_lapic;
        watchdog_stalled_pit_ticks = 0;
        log("[CLOCK-EVENT-FAULT] INJECT LAPIC STOP\r\n");
        // Stop hardware without selecting PIT or clearing periodic ownership.
        valid = ApicIrq::stop_timer_calibration();
        X86::restore_interrupts(flags);
    }
    if (valid) {
        // The busy Ring 3 process cannot return voluntarily. Recovery must
        // occur through IRQ0 and subsequent PIT-driven timer preemption.
        valid = false;
        for (uint32_t attempt = 0; attempt < Process::MaxProcesses * 2u; ++attempt) {
            if (!Process::Manager::dispatch_one() || !Process::Manager::inspect(pid, process)) break;
            if (process.state == Process::State::Ready &&
                process.reason == Process::StopReason::QuantumExpired && process.cpu_ticks > cpu_before) {
                valid = true;
                break;
            }
        }
        const auto flags = X86::save_and_disable_interrupts();
        const uint64_t pit_delta = ApicIrq::delivered(0) - start_pit;
        const uint64_t tick_delta = Clock::ticks64() - start_ticks;
        const uint64_t now = ClockSource::nanoseconds();
        const uint64_t lapic_delta = ApicIrq::timer_delivered() - stopped_lapic;
        valid = valid && ClockEvent::backend() == ClockEvent::Backend::Pit &&
            current_status == Status::CalibrationFailed && lapic_delta == 0 &&
            pit_delta >= 10 && tick_delta > 0 && tick_delta <= pit_delta &&
            now >= start_ns && ClockSource::backend() == ClockSource::Backend::Hpet;
        X86::restore_interrupts(flags);
        log("[CLOCK-EVENT-FAULT] PIT EVENTS="); hex(static_cast<uint32_t>(pit_delta)); log("\r\n");
        log("[CLOCK-EVENT-FAULT] SCHEDULER TICKS="); hex(static_cast<uint32_t>(tick_delta)); log("\r\n");
        log("[CLOCK-EVENT-FAULT] LAPIC EVENTS="); hex(static_cast<uint32_t>(lapic_delta)); log("\r\n");
        if (valid) log("[CLOCK-EVENT-FAULT] PIT RING3 PREEMPTION PASS\r\n");
    }
    if (!Process::Manager::terminate(pid, 0)) valid = false;
    if (!Process::Manager::reap(pid)) valid = false;
    if (Process::Manager::inspect(pid, process)) valid = false;
    log(valid ? "[CLOCK-EVENT-FAULT] WATCHDOG RECOVERY AND REAP PASS\r\n" :
                "[CLOCK-EVENT-FAULT] TEST FAILED\r\n");
}
#endif

Status status() { return current_status; }
const Info* info() {
    return current_status == Status::Ready || current_status == Status::Calibrated || current_status == Status::Active
        ? &discovered : nullptr;
}
}
