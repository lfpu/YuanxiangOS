#include "clock_source.h"
#include "clock_source_math.h"
#include "clock_source_mode.h"
#include "../boot/boot_info.h"
#include "clock.h"
#include "apic_irq.h"
#include "hpet_probe.h"
#include "../memory/device_mmio.h"
#include "../arch/x86/interrupt_state.h"
#include "../port.h"

namespace YuanxiangOS::Platform::ClockSource {
namespace {
constexpr uint32_t GeneralConfig = 0x10;
constexpr uint32_t MainCounter = 0xf0;
constexpr uint32_t TimerConfig = 0x100;
constexpr uint32_t TimerStride = 0x20;
constexpr uint64_t Enable = 1ULL;
constexpr uint64_t InterruptEnable = 1ULL << 2;
constexpr uint64_t FsbEnable = 1ULL << 14;
constexpr uint32_t MaximumPolls = 100000;

Backend selected = Backend::Pit;
bool initialized = false;
uintptr_t hpet_base = 0;
uint32_t hpet_period = 0;
uint64_t counter_origin = 0;
uint64_t time_origin = 0;
uint64_t last_time = 0;
uint64_t previous_counter = 0;
uint64_t previous_progress_tick = 0;

// Keep the HPET progress watchdog and PIT fallback clock independent
// of the selected scheduler event source.
uint64_t reference_ticks() {
    return ApicIrq::active() ? ApicIrq::delivered(0) : Clock::ticks64();
}
uint64_t pit_fallback_epoch = 0;
uint64_t pit_fallback_tick = 0;
#if defined(YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE)
enum class Fault { None, Stall, Regression, Configuration };
Fault injected_fault = Fault::None;
uint64_t frozen_counter = 0;
#endif

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

uint64_t read64(uintptr_t base, uint32_t offset) {
    return *reinterpret_cast<const volatile uint64_t*>(base + offset);
}

void write64(uintptr_t base, uint32_t offset, uint64_t value) {
    *reinterpret_cast<volatile uint64_t*>(base + offset) = value;
    asm volatile("" ::: "memory");
}

void log_number(uint64_t value) {
    char digits[21] = {};
    unsigned position = 20;
    do {
        digits[--position] = static_cast<char>('0' + value % 10ULL);
        value /= 10ULL;
    } while (value);
    log(digits + position);
}

bool reject(const char* reason) {
    log(reason);
    return false;
}

bool restore_configuration(uintptr_t base, uint64_t original) {
    write64(base, GeneralConfig, original);
    if (read64(base, GeneralConfig) != original) {
        log("[CLOCK-SOURCE] HPET ROLLBACK FAILED\r\n");
        // Do not continue with an unknown hardware configuration.
        for (;;) asm volatile("cli; hlt" ::: "memory");
    }
    log("[CLOCK-SOURCE] HPET CONFIGURATION RESTORED\r\n");
    return false;
}

bool start_hpet() {
    const auto* info = HpetProbe::info();
    if (!info || !info->counter_64bit || !ClockSourceMath::valid_period(info->period_femtoseconds) ||
        info->timer_count < 3 || info->timer_count > 32)
        return reject("[CLOCK-SOURCE] HPET PREREQUISITES REJECTED\r\n");
    const uintptr_t base = static_cast<uintptr_t>(info->physical_address);
    if (!Memory::validate_device_mmio(base, Memory::PageSize) ||
        Memory::VirtualMemory::active_directory() != Memory::VirtualMemory::kernel_directory())
        return reject("[CLOCK-SOURCE] HPET MMIO REJECTED\r\n");
    const uint64_t capabilities = read64(base, 0);
    if (static_cast<uint32_t>(capabilities) != info->block_id ||
        static_cast<uint32_t>(capabilities >> 32) != info->period_femtoseconds)
        return reject("[CLOCK-SOURCE] HPET CAPABILITY CHANGE REJECTED\r\n");
    const uint64_t original = read64(base, GeneralConfig);
    // Initial implementation never takes ownership of a running timer.
    if (original != 0)
        return reject("[CLOCK-SOURCE] HPET EXISTING CONFIGURATION REJECTED\r\n");
    // Starting the main counter must not activate an existing comparator IRQ.
    for (uint32_t i = 0; i < info->timer_count; ++i) {
        const uint64_t configuration = read64(base, TimerConfig + i * TimerStride);
        if (configuration == UINT64_MAX || (configuration & (InterruptEnable | FsbEnable)))
            return reject("[CLOCK-SOURCE] HPET COMPARATOR CONFIGURATION REJECTED\r\n");
    }
    const uint64_t before = read64(base, MainCounter);
    // Enable only the main counter. Never reset it or change comparators.
    write64(base, GeneralConfig, original | Enable);
    if (read64(base, GeneralConfig) != Enable) {
        log("[CLOCK-SOURCE] HPET ENABLE REJECTED\r\n");
        return restore_configuration(base, original);
    }
    uint64_t previous = before;
    unsigned advances = 0;
    for (uint32_t poll = 0; poll < MaximumPolls; ++poll) {
        const uint64_t current = read64(base, MainCounter);
        const uint64_t delta = ClockSourceMath::elapsed(previous, current);
        if (delta > UINT64_MAX / 2ULL) {
            log("[CLOCK-SOURCE] HPET COUNTER REGRESSION\r\n");
            return restore_configuration(base, original);
        }
        if (delta) {
            previous = current;
            if (++advances >= 3) break;
        }
        asm volatile("pause");
    }
    if (advances < 3 || read64(base, GeneralConfig) != Enable) {
        log("[CLOCK-SOURCE] HPET COUNTER VALIDATION REJECTED\r\n");
        return restore_configuration(base, original);
    }
    hpet_base = base;
    hpet_period = info->period_femtoseconds;
    counter_origin = previous;
    previous_counter = previous;
    previous_progress_tick = reference_ticks();
    time_origin = ClockSourceMath::pit_nanoseconds(Clock::ticks64());
    if (time_origin < last_time) time_origin = last_time;
    selected = Backend::Hpet;
    log("[CLOCK-SOURCE] HPET COUNTER ADVANCE PASS\r\n");
    log("[CLOCK-SOURCE] HPET LEGACY REPLACEMENT DISABLED\r\n");
    log("[CLOCK-SOURCE] HPET BACKEND ACTIVE\r\n");
    return true;
}
}

bool initialize(bool request_hpet) {
    const auto flags = X86::save_and_disable_interrupts();
    if (!initialized) {
        initialized = true;
        // Establish the absolute-time epoch after the boot IRQ transition.
        // APIC delivery counters start at zero, unlike existing Clock ticks.
        pit_fallback_epoch = ClockSourceMath::pit_nanoseconds(Clock::ticks64());
        pit_fallback_tick = reference_ticks();
        if (request_hpet && !start_hpet())
            log("[CLOCK-SOURCE] HPET REQUEST REJECTED; PIT RETAINED\r\n");
        if (selected == Backend::Pit)
            log("[CLOCK-SOURCE] PIT BACKEND ACTIVE\r\n");
        log("[CLOCK-EVENT] PIT 100 HZ RETAINED\r\n");
    }
    const bool result = !request_hpet || selected == Backend::Hpet;
    X86::restore_interrupts(flags);
    return result;
}

void configure_from_boot() {
    const auto* boot = Boot::info();
    const char* command_line = nullptr;
    if (boot && (boot->flags & (1u << 2)))
        command_line = reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline));
    const Request request = parse_request(command_line);
    if (request == Request::Invalid)
        log("[CLOCK-SOURCE] INVALID BOOT REQUEST; PIT RETAINED\r\n");
    initialize(request == Request::Hpet);
}

Backend backend() { return selected; }

#if defined(YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE)
void fault_test_poll() {
    enum class Stage { Waiting, Injected, Recovering, Finished };
    static Stage stage = Stage::Waiting;
    static Fault requested_fault = Fault::None;
    static uint64_t start_tick = 0;
    static uint64_t transition_tick = 0;
    static uint64_t transition_time = 0;
    static uint64_t previous_time = 0;
    static bool armed = false;
    if (stage == Stage::Finished) return;
    const auto flags = X86::save_and_disable_interrupts();
    const auto finish = [&](bool passed) {
        injected_fault = Fault::None;
        stage = Stage::Finished;
        X86::restore_interrupts(flags);
        log(passed ? "[CLOCK-FAULT] CONTINUITY AND RECOVERY PASS\r\n" : "[CLOCK-FAULT] TEST FAILED\r\n");
    };
    if (!armed) {
        armed = true;
        const auto* boot = Boot::info();
        const char* cursor = boot && (boot->flags & (1u << 2)) ?
            reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
        unsigned matches = 0;
        if (cursor) while (*cursor) {
            while (whitespace(*cursor)) ++cursor;
            const char* begin = cursor;
            while (*cursor && !whitespace(*cursor)) ++cursor;
            if (token_equals(begin, cursor, "yuanxiangos.clockfault=stall")) {
                requested_fault = Fault::Stall; ++matches;
            } else if (token_equals(begin, cursor, "yuanxiangos.clockfault=regression")) {
                requested_fault = Fault::Regression; ++matches;
            } else if (token_equals(begin, cursor, "yuanxiangos.clockfault=configuration")) {
                requested_fault = Fault::Configuration; ++matches;
            }
        }
        if (matches == 0) {
            stage = Stage::Finished;
            X86::restore_interrupts(flags);
            return;
        }
        if (matches != 1 || selected != Backend::Hpet) { finish(false); return; }
        start_tick = reference_ticks();
        previous_time = nanoseconds();
        log("[CLOCK-FAULT] RUNTIME TEST ARMED\r\n");
    }
    const uint64_t tick = reference_ticks();
    if (stage == Stage::Waiting) {
        if (tick - start_tick < 5) {
            X86::restore_interrupts(flags);
            return;
        }
        previous_time = nanoseconds();
        if (selected != Backend::Hpet) { finish(false); return; }
        frozen_counter = previous_counter;
        injected_fault = requested_fault;
        start_tick = tick;
        stage = Stage::Injected;
        log(requested_fault == Fault::Stall ? "[CLOCK-FAULT] INJECT STALL\r\n" :
            requested_fault == Fault::Regression ? "[CLOCK-FAULT] INJECT REGRESSION\r\n" :
            "[CLOCK-FAULT] INJECT CONFIGURATION\r\n");
    }
    const uint64_t now = nanoseconds();
    if (now < previous_time || now == UINT64_MAX) { finish(false); return; }
    if (stage == Stage::Injected) {
        if (selected == Backend::Pit) {
            const uint64_t delay = tick - start_tick;
            if (now != previous_time ||
                (requested_fault == Fault::Stall && delay < 10) ||
                (requested_fault != Fault::Stall && delay != 0)) { finish(false); return; }
            transition_tick = tick;
            transition_time = now;
            injected_fault = Fault::None;
            stage = Stage::Recovering;
            log("[CLOCK-FAULT] TRANSITION CONTINUITY PASS\r\n");
        } else if (tick - start_tick >= 30) { finish(false); return; }
    } else if (stage == Stage::Recovering) {
        const uint64_t elapsed = ClockSourceMath::pit_nanoseconds(tick - transition_tick);
        if (selected != Backend::Pit || now - transition_time != elapsed) { finish(false); return; }
        if (tick - transition_tick >= 20) { finish(true); return; }
    }
    previous_time = now;
    X86::restore_interrupts(flags);
}
#endif

bool verify() {
    constexpr uint64_t RequiredPitTicks = 10;
    constexpr uint32_t PollLimit = 50000000u;
    const Backend expected = backend();
    // Capture the reference tick and elapsed time in one interrupt-protected
    // snapshot. Independent reads may straddle a PIT interrupt boundary.
    const auto initial_flags = X86::save_and_disable_interrupts();
    const uint64_t tick_start = Clock::ticks64();
    const uint64_t time_start = nanoseconds();
    X86::restore_interrupts(initial_flags);
    uint64_t previous = time_start;
    uint64_t elapsed_ticks = 0;
    bool sub_tick_progress = false;
    bool monotonic = true;
    uint64_t previous_tick = tick_start;
    for (uint32_t poll = 0; poll < PollLimit; ++poll) {
        // Keep each sample coherent while allowing PIT delivery between samples.
        const auto sample_flags = X86::save_and_disable_interrupts();
        const uint64_t sample_tick = Clock::ticks64();
        const uint64_t current = nanoseconds();
        X86::restore_interrupts(sample_flags);
        if (current < previous || backend() != expected) {
            monotonic = false;
            break;
        }
        if (sample_tick == previous_tick && current > previous &&
            current - previous < 10000000ULL)
            sub_tick_progress = true;
        previous = current;
        previous_tick = sample_tick;
        elapsed_ticks = sample_tick - tick_start;
        if (elapsed_ticks >= RequiredPitTicks) break;
        asm volatile("pause");
    }
    const uint64_t elapsed_ns = previous - time_start;
    const uint64_t reference_ns = ClockSourceMath::pit_nanoseconds(elapsed_ticks);
    bool valid = monotonic && elapsed_ticks >= RequiredPitTicks && elapsed_ns != 0;
    if (expected == Backend::Hpet) {
        // Broad boot-time plausibility check, not precision calibration.
        // Allow VM scheduling jitter and PIT tick boundary uncertainty.
        valid = valid && sub_tick_progress && elapsed_ns >= reference_ns / 2ULL &&
                elapsed_ns <= reference_ns * 2ULL;
    } else {
        valid = valid && elapsed_ns == reference_ns && !sub_tick_progress;
    }
    // Preserve quantitative evidence for both successful and failed checks.
    log("[CLOCK-SOURCE] CROSS CHECK TICKS="); log_number(elapsed_ticks); log("\r\n");
    log("[CLOCK-SOURCE] CROSS CHECK ELAPSED NS="); log_number(elapsed_ns); log("\r\n");
    log("[CLOCK-SOURCE] CROSS CHECK REFERENCE NS="); log_number(reference_ns); log("\r\n");
    log(monotonic ? "[CLOCK-SOURCE] SAMPLE ORDER VALID\r\n" : "[CLOCK-SOURCE] SAMPLE ORDER INVALID\r\n");
    log(sub_tick_progress ? "[CLOCK-SOURCE] SUB TICK PROGRESS OBSERVED\r\n" : "[CLOCK-SOURCE] NO SUB TICK PROGRESS OBSERVED\r\n");
    if (!valid) {
        const auto flags = X86::save_and_disable_interrupts();
        if (selected == Backend::Hpet) {
            if (read64(hpet_base, GeneralConfig) == Enable)
                restore_configuration(hpet_base, 0);
            selected = Backend::Pit;
            pit_fallback_epoch = last_time;
            pit_fallback_tick = reference_ticks();
        }
        X86::restore_interrupts(flags);
        log("[CLOCK-SOURCE] CROSS CHECK FAILED; PIT RETAINED\r\n");
        return false;
    }
    log("[CLOCK-SOURCE] MONOTONIC PROGRESS PASS\r\n");
    if (expected == Backend::Hpet) {
        log("[CLOCK-SOURCE] HPET SUB TICK RESOLUTION PASS\r\n");
        log("[CLOCK-SOURCE] HPET PIT CROSS CHECK PASS\r\n");
    } else {
        log("[CLOCK-SOURCE] PIT TIME CONTRACT PASS\r\n");
    }
    return true;
}

uint64_t nanoseconds() {
    const auto flags = X86::save_and_disable_interrupts();
    uint64_t value = 0;
    if (selected == Backend::Hpet) {
        uint64_t current = read64(hpet_base, MainCounter);
        uint64_t configuration = read64(hpet_base, GeneralConfig);
#if defined(YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE)
        // Inject read-side faults only. Physical HPET registers are unchanged.
        if (injected_fault == Fault::Stall) current = frozen_counter;
        if (injected_fault == Fault::Regression) current = previous_counter - 1ULL;
        if (injected_fault == Fault::Configuration) configuration = 0;
#endif
        const uint64_t tick = reference_ticks();
        const uint64_t delta = ClockSourceMath::elapsed(previous_counter, current);
        // Reject backwards movement, unexpected configuration changes or a
        // stalled counter observed across ten independent PIT ticks.
        const bool regressed = delta > UINT64_MAX / 2ULL;
        const bool configuration_changed = configuration != Enable;
        const bool stalled = !delta && tick - previous_progress_tick >= 10;
        if (regressed || configuration_changed || stalled) {
            if (regressed) log("[CLOCK-SOURCE] RUNTIME COUNTER REGRESSION\r\n");
            else if (configuration_changed) log("[CLOCK-SOURCE] RUNTIME CONFIGURATION CHANGED\r\n");
            else log("[CLOCK-SOURCE] RUNTIME COUNTER STALLED\r\n");
            selected = Backend::Pit;
            pit_fallback_epoch = last_time;
            pit_fallback_tick = tick;
            log("[CLOCK-SOURCE] HPET RUNTIME FAILURE; PIT RETAINED\r\n");
            value = last_time;
        } else {
            if (delta) previous_progress_tick = tick;
            previous_counter = current;
            const uint64_t counts = ClockSourceMath::elapsed(counter_origin, current);
            const uint64_t elapsed = ClockSourceMath::to_nanoseconds(counts, hpet_period);
            value = elapsed > UINT64_MAX - time_origin ? UINT64_MAX : time_origin + elapsed;
        }
    } else if (!initialized) {
        // Early driver initialization may request time before ClockSource
        // configuration. Preserve the original scheduler tick epoch until
        // the independent monotonic reference has been established.
        value = ClockSourceMath::pit_nanoseconds(Clock::ticks64());
    } else {
        const uint64_t elapsed = ClockSourceMath::pit_nanoseconds(reference_ticks() - pit_fallback_tick);
        value = elapsed > UINT64_MAX - pit_fallback_epoch ? UINT64_MAX : pit_fallback_epoch + elapsed;
    }
    // Single-BSP serialization; SMP will require an explicit shared lock.
    if (value < last_time) value = last_time;
    last_time = value;
    X86::restore_interrupts(flags);
    return value;
}
}
