#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#include "ap_multi_ipi_policy.h"
#endif
#include "apic_irq.h"
#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
#include "ap_startup_ipi.h"
#endif
#include "cpu_topology.h"
#include "irq_affinity_policy.h"
#include "msi_message.h"
#include "apic_probe.h"
#include "apic_redirection.h"
#include "apic_timer_encoding.h"
#include "apic_timer_ownership.h"
#include "irq_mode.h"
#include "clock.h"
#include "clock_event.h"
#include "../boot/boot_info.h"
#include "../memory/device_mmio.h"
#include "../arch/x86/interrupt_state.h"
#include "../port.h"

namespace YuanxiangOS::Platform::ApicIrq {
namespace {
constexpr uint32_t Tpr = 0x80;
constexpr uint32_t Eoi = 0xb0;
constexpr uint32_t Svr = 0xf0;
constexpr uint32_t Isr = 0x100;
constexpr uint32_t Irr = 0x200;
constexpr uint32_t LvtMask = 1u << 16;
constexpr uint8_t SupportedIrqs[] = {0, 1, 12};

struct RouteState {
    ApicRoute route;
    ApicRedirection encoding;
    bool configured;
};
struct ControllerState {
    uintptr_t address;
    uint32_t pins;
    uint32_t selector;
    ApicRedirection original[MaxIoApicPins];
};
struct LocalState {
    uint32_t offset;
    uint32_t original;
};

ControllerState controllers[Boot::ACPI::MaxIoControllers]{};
LocalState local_saved[9]{};
RouteState routes[16]{};
volatile uint64_t counters[16]{};
uint32_t controller_count = 0;
uint32_t local_saved_count = 0;
uintptr_t local_base = 0;
uint8_t master_mask = 0xff, slave_mask = 0xff;
bool running = false;
bool local_timer_owned = false;
bool periodic_probe_running = false;
bool one_shot_running = false;
volatile uint64_t one_shot_events = 0;
volatile uint64_t local_timer_delivered = 0;

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

[[noreturn]] void fatal(const char* text) {
    asm volatile("cli" ::: "memory");
    log(text);
    for (;;) asm volatile("hlt");
}

uint32_t local_read(uint32_t offset) {
    return *reinterpret_cast<const volatile uint32_t*>(local_base + offset);
}
void local_write(uint32_t offset, uint32_t value) {
    *reinterpret_cast<volatile uint32_t*>(local_base + offset) = value;
    (void)local_read(0x20);
}
uint32_t io_read(const ControllerState& controller, uint8_t index) {
    *reinterpret_cast<volatile uint32_t*>(controller.address) = index;
    return *reinterpret_cast<const volatile uint32_t*>(controller.address + 0x10);
}
void io_write(const ControllerState& controller, uint8_t index, uint32_t value) {
    *reinterpret_cast<volatile uint32_t*>(controller.address) = index;
    *reinterpret_cast<volatile uint32_t*>(controller.address + 0x10) = value;
}
ApicRedirection read_entry(const ControllerState& controller, uint32_t pin) {
    uint8_t low = 0, high = 0;
    if (!redirection_registers(pin, low, high)) return {UINT32_MAX, UINT32_MAX};
    return {io_read(controller, low), io_read(controller, high)};
}
bool write_entry(const ControllerState& controller, uint32_t pin, const ApicRedirection& value) {
    uint8_t low = 0, high = 0;
    if (pin >= controller.pins || !redirection_registers(pin, low, high)) return false;
    const uint32_t previous = io_read(controller, low);
    if (previous == UINT32_MAX) return false;
    io_write(controller, low, (previous & ApicRedirectionWritableLow) | ApicRedirectionMask);
    if (!(io_read(controller, low) & ApicRedirectionMask)) return false;
    io_write(controller, high, value.high & ApicRedirectionWritableHigh);
    io_write(controller, low, value.low & ApicRedirectionWritableLow);
    return redirection_matches(value, read_entry(controller, pin));
}
void restore_selectors() {
    for (uint32_t i = 0; i < controller_count; ++i)
        *reinterpret_cast<volatile uint32_t*>(controllers[i].address) = controllers[i].selector & 0xffu;
}
bool local_queues_empty() {
    for (unsigned i = 0; i < 8; ++i) {
        if (local_read(Isr + i * 0x10u) || local_read(Irr + i * 0x10u)) return false;
    }
    return true;
}
bool save_local(uint32_t offset) {
    if (local_saved_count >= sizeof(local_saved) / sizeof(local_saved[0])) return false;
    const uint32_t value = local_read(offset);
    if (value == UINT32_MAX) return false;
    local_saved[local_saved_count++] = {offset, value};
    return true;
}

// Shared BSP destination validation for external interrupt delivery.
// The caller serializes controller operations on the BSP.
bool resolve_bsp_destination(uint32_t logical_id,uint32_t& destination) {
    destination=UINT32_MAX;
    if (!local_base || CpuTopology::status()!=CpuTopology::Status::Ready ||
        ApicProbe::status()!=ApicProbe::Status::Ready) return false;
    const auto* local=ApicProbe::local();
    const uint32_t observed=local_read(0x20);
    if (!local || observed==UINT32_MAX) return false;
    return IrqAffinity::resolve_bsp(CpuTopology::runtime_table(),logical_id,
        CpuTopology::features().bsp_apic_id,local->id,observed>>24,destination);
}

// Validate and snapshot every controller before changing delivery.
bool prepare() {
    if (ApicProbe::status() != ApicProbe::Status::Ready) return false;
    const auto* local = ApicProbe::local();
    if (!local || local->id >= 255u || local->maximum_lvt < 5 || local->maximum_lvt > 6) return false;
    if (!Memory::validate_device_mmio(local->physical_address, Memory::PageSize)) return false;
    local_base = static_cast<uintptr_t>(local->physical_address);
    uint32_t destination=UINT32_MAX;
    if (!resolve_bsp_destination(0,destination)) return false;
    if (!local_queues_empty()) return false;
    master_mask = inb(0x21);
    slave_mask = inb(0xa1);
    // Only timer, keyboard, cascade and mouse may currently be enabled.
    if ((uint8_t(~master_mask) & ~0x07u) || (uint8_t(~slave_mask) & ~0x10u) || (master_mask & 1u)) return false;
    controller_count = ApicProbe::io_controller_count();
    if (!controller_count || controller_count > Boot::ACPI::MaxIoControllers) return false;
    for (uint32_t i = 0; i < controller_count; ++i) {
        const auto* info = ApicProbe::io_controller(i);
        if (!info || !Memory::validate_device_mmio(info->physical_address, Memory::PageSize) ||
            !info->redirection_count || info->redirection_count > MaxIoApicPins) return false;
        controllers[i].address = static_cast<uintptr_t>(info->physical_address);
        controllers[i].pins = info->redirection_count;
    }
    for (uint8_t irq : SupportedIrqs) {
        auto& entry = routes[irq];
        if (!ApicProbe::resolve_legacy_irq(irq, entry.route)) return false;
        if (entry.route.controller_index >= controller_count ||
            entry.route.pin >= controllers[entry.route.controller_index].pins) return false;
        if (!encode_apic_redirection(entry.route, destination, uint8_t(32 + irq), true, entry.encoding)) return false;
        for (uint8_t previous : SupportedIrqs) {
            if (previous == irq) break;
            if (routes[previous].configured && routes[previous].route.gsi == entry.route.gsi) return false;
        }
        entry.configured = true;
    }
    local_saved_count = 0;
    const uint32_t offsets[] = {Tpr, Svr, 0x320, 0x330, 0x340, 0x350, 0x360, 0x370};
    for (uint32_t offset : offsets) if (!save_local(offset)) return false;
    if (local->maximum_lvt >= 6 && !save_local(0x2f0)) return false;
    for (uint32_t i = 0; i < controller_count; ++i) {
        auto& controller = controllers[i];
        auto* selector = reinterpret_cast<volatile uint32_t*>(controller.address);
        controller.selector = *selector;
        for (uint32_t pin = 0; pin < controller.pins; ++pin) {
            const auto value = read_entry(controller, pin);
            // Do not take over an in-flight level-triggered interrupt.
            if (value.low == UINT32_MAX || value.high == UINT32_MAX ||
                (value.low & ((1u << 12) | (1u << 14)))) {
                *selector = controller.selector & 0xffu;
                return false;
            }
            controller.original[pin] = value;
        }
        *selector = controller.selector & 0xffu;
    }
    return true;
}

bool mask_all_io() {
    for (uint32_t i = 0; i < controller_count; ++i) {
        const auto& controller = controllers[i];
        for (uint32_t pin = 0; pin < controller.pins; ++pin) {
            uint8_t low = 0, high = 0;
            if (!redirection_registers(pin, low, high)) return false;
            const uint32_t value = io_read(controller, low);
            if (value == UINT32_MAX) return false;
            io_write(controller, low, (value & ApicRedirectionWritableLow) | ApicRedirectionMask);
            const uint32_t observed = io_read(controller, low);
            if (observed == UINT32_MAX || !(observed & ApicRedirectionMask)) return false;
        }
    }
    return true;
}

bool restore_previous() {
    // Only roll back before the new backend begins interrupt delivery.
    if (!mask_all_io() || !local_queues_empty()) return false;
    bool ok = true;
    for (uint32_t i = local_saved_count; i; --i) {
        const auto& item = local_saved[i - 1];
        local_write(item.offset, item.original);
        const uint32_t mask = item.offset == Tpr ? 0xffu :
            item.offset == Svr ? 0x11ffu :
            item.offset == 0x320 ? 0x000700ffu : 0x0001a7ffu;
        if ((local_read(item.offset) ^ item.original) & mask) ok = false;
    }
    for (uint32_t i = 0; i < controller_count; ++i) {
        const auto& controller = controllers[i];
        for (uint32_t pin = 0; pin < controller.pins; ++pin) {
            if (!write_entry(controller, pin, controller.original[pin])) ok = false;
        }
    }
    restore_selectors();
    if (!ok) return false;
    outb(0x21, master_mask);
    outb(0xa1, slave_mask);
    return inb(0x21) == master_mask && inb(0xa1) == slave_mask;
}

bool configure_hardware() {
    outb(0x21, 0xff);
    outb(0xa1, 0xff);
    if (inb(0x21) != 0xff || inb(0xa1) != 0xff || !mask_all_io()) return false;
    for (uint32_t i = 0; i < local_saved_count; ++i) {
        const auto& item = local_saved[i];
        if (item.offset == Tpr || item.offset == Svr) continue;
        local_write(item.offset, item.original | LvtMask);
        if (!(local_read(item.offset) & LvtMask)) return false;
    }
    local_write(Tpr, 0);
    // Use a dedicated spurious vector and ensure EOI broadcast remains enabled.
    local_write(Svr, (local_read(Svr) & ~0x11ffu) | 0x100u | ApicSpuriousVector);
    if ((local_read(Tpr) & 0xffu) || (local_read(Svr) & 0x11ffu) != 0x1ffu) return false;
    // Prepare every required route in masked state before exposing any source.
    for (uint8_t irq : SupportedIrqs) {
        auto& entry = routes[irq];
        if (!write_entry(controllers[entry.route.controller_index], entry.route.pin, entry.encoding)) return false;
    }
    restore_selectors();
    return local_queues_empty();
}

bool enable_preexisting_sources() {
    for (uint8_t irq : SupportedIrqs) {
        auto& entry = routes[irq];
        const bool was_enabled = irq < 8 ? !(master_mask & (1u << irq)) : !(slave_mask & (1u << (irq - 8)));
        if (!was_enabled) continue;
        auto encoding = entry.encoding;
        encoding.low &= ~ApicRedirectionMask;
        if (!write_entry(controllers[entry.route.controller_index], entry.route.pin, encoding)) return false;
        entry.encoding = encoding;
    }
    restore_selectors();
    return true;
}

}

void configure_from_boot() {
    if (running) return;
    const auto* info = Boot::info();
    const char* command_line = info && (info->flags & (1u << 2)) && info->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline)) : nullptr;
    const auto mode = parse_irq_mode(command_line);
    if (mode == IrqMode::Invalid) {
        log("[IRQ] INVALID MODE; PIC RETAINED\r\n");
        return;
    }
    if (mode == IrqMode::Pic) {
        log("[IRQ] PIC BACKEND SELECTED\r\n");
        return;
    }
    const auto flags = X86::save_and_disable_interrupts();
    if (!prepare()) {
        log("[IRQ] APIC PREREQUISITES REJECTED; PIC RETAINED\r\n");
        X86::restore_interrupts(flags);
        return;
    }
    if (!configure_hardware()) {
        if (!restore_previous()) fatal("[IRQ] APIC ROLLBACK FAILED\r\n");
        log("[IRQ] APIC CONFIGURATION REJECTED; PIC RESTORED\r\n");
        X86::restore_interrupts(flags);
        return;
    }
    // Publish the backend before unmasking any new interrupt source.
    // Once delivery is possible, do not attempt an unsafe PIC rollback.
    running = true;
    if (!enable_preexisting_sources()) fatal("[IRQ] APIC SOURCE ENABLE FAILED\r\n");
    for (uint8_t irq:SupportedIrqs) {
        if (!verify_legacy_affinity(irq,0)) fatal("[IRQ-AFFINITY] BSP ROUTE READBACK FAILED\r\n");
        if (verify_legacy_affinity(irq,1) || verify_legacy_affinity(irq,UINT32_MAX))
            fatal("[IRQ-AFFINITY] UNAUTHORIZED TARGET ACCEPTED\r\n");
    }
    log("[IRQ-AFFINITY] THREE BSP ROUTES VERIFIED; AP TARGETS REJECTED\r\n");
    log("[IRQ] APIC BACKEND ACTIVE\r\n");
    X86::restore_interrupts(flags);
}

bool active() { return running; }

#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
bool send_multi_startup_message(uint32_t logical_id, uint32_t destination, bool startup, bool published) {
    namespace Ipi = ApStartup::Ipi;
    namespace MultiIpi = ApStartup::MultiIpi;
    static MultiIpi::Policy policy{};
    uint32_t bsp = UINT32_MAX;
    const auto& table = CpuTopology::runtime_table();
    const auto* bootstrap = table.get(0);
    if (!running || !local_base || !bootstrap || !message_destination(bsp) ||
        bsp != bootstrap->apic_id || !enabled(0)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    Ipi::Command command{};
    const auto kind = startup ? Ipi::Kind::Sipi : Ipi::Kind::Init;
    if (!policy.begin(table, logical_id, destination, published, kind, command)) {
        X86::restore_interrupts(flags);
        return false;
    }
    const auto wait_idle = []() {
        for (uint32_t spin = 0; spin < 1000000u; ++spin) {
            const uint32_t value = local_read(Ipi::IcrLow);
            if (value == UINT32_MAX) return false;
            if (Ipi::delivery_idle(value)) return true;
            asm volatile("pause" ::: "memory");
        }
        return false;
    };
    bool ok = wait_idle();
    if (ok) {
        local_write(Ipi::IcrHigh, command.high);
        const uint32_t observed = local_read(Ipi::IcrHigh);
        ok = observed != UINT32_MAX && (observed & 0xff000000u) == command.high;
    }
    if (ok) {
        local_write(Ipi::IcrLow, command.low);
        ok = wait_idle();
    }
    const bool recorded = policy.finish(logical_id, ok);
    X86::restore_interrupts(flags);
    return ok && recorded;
}
#endif

#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
bool send_startup_message(uint32_t destination, bool startup) {
    namespace Ipi = ApStartup::Ipi;
    // No retries after any failed or uncertain hardware delivery.
    static uint8_t phase = 0;
    if (phase != (startup ? 1u : 0u)) return false;
    uint32_t bsp = UINT32_MAX;
    const auto* target = CpuTopology::runtime_table().get(1);
    if (!running || !local_base || !target ||
        target->state != CpuRuntime::State::StartupPending ||
        !message_destination(bsp) || !enabled(0)) return false;
    Ipi::Command command{};
    if (!Ipi::encode(startup ? Ipi::Kind::Sipi : Ipi::Kind::Init,
                     destination, bsp, target->apic_id, Ipi::FixtureVector, command)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    phase = 0xff;
    const auto wait_idle = []() {
        for (uint32_t spin = 0; spin < 1000000u; ++spin) {
            const uint32_t value = local_read(Ipi::IcrLow);
            if (value == UINT32_MAX) return false;
            if (Ipi::delivery_idle(value)) return true;
            asm volatile("pause" ::: "memory");
        }
        return false;
    };
    bool ok = wait_idle();
    if (ok) {
        local_write(Ipi::IcrHigh, command.high);
        if ((local_read(Ipi::IcrHigh) & 0xff000000u) != command.high) ok = false;
    }
    if (ok) {
        local_write(Ipi::IcrLow, command.low);
        ok = wait_idle();
    }
    if (ok) phase = startup ? 2 : 1;
    X86::restore_interrupts(flags);
    return ok;
}
#endif

bool message_destination(uint32_t& destination) {
    destination = UINT32_MAX;
    if (!running || !local_base) return false;
    const auto flags=X86::save_and_disable_interrupts();
    const bool valid=resolve_bsp_destination(0,destination);
    X86::restore_interrupts(flags);
    return valid;
}

bool verify_legacy_affinity(uint8_t irq,uint32_t logical_id) {
    if (!running || irq>=16 || !routes[irq].configured) return false;
    const auto flags=X86::save_and_disable_interrupts();
    uint32_t destination=UINT32_MAX;
    bool valid=false;
    const auto& entry=routes[irq];
    if (resolve_bsp_destination(logical_id,destination) &&
        entry.route.controller_index<controller_count) {
        const auto& controller=controllers[entry.route.controller_index];
        if (entry.route.pin<controller.pins) {
            auto* selector=reinterpret_cast<volatile uint32_t*>(controller.address);
            const uint32_t saved=*selector;
            if (saved!=UINT32_MAX) {
                const auto observed=read_entry(controller,entry.route.pin);
                *selector=saved&0xffu;
                valid=verify_bsp_redirection(entry.encoding,observed,destination);
            }
        }
    }
    X86::restore_interrupts(flags);
    return valid;
}

bool message_vector_idle(uint8_t vector) {
    if (!running || !local_base || !Msi::valid_vector(vector)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const uint32_t offset = (vector / 32u) * 0x10u;
    const uint32_t bit = 1u << (vector % 32u);
    const uint32_t pending = local_read(Irr + offset);
    const uint32_t servicing = local_read(Isr + offset);
    const bool idle = pending != UINT32_MAX && servicing != UINT32_MAX && !((pending | servicing) & bit);
    X86::restore_interrupts(flags);
    return idle;
}

bool begin_message(uint8_t vector) {
    if (!running || !local_base || !Msi::valid_vector(vector)) return false;
    const uint32_t servicing = local_read(Isr + (vector / 32u) * 0x10u);
    if (servicing == UINT32_MAX) fatal("[IRQ] MESSAGE ISR READ FAILED\r\n");
    return (servicing & (1u << (vector % 32u))) != 0;
}

void acknowledge_message(uint8_t vector) {
    if (begin_message(vector)) local_write(Eoi, 0);
}

bool timer_owned() { return running && local_timer_owned; }

bool acquire_timer() {
    namespace Timer = ApicTimerEncoding;
    if (!running || !local_base || !enabled(0)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    if (local_timer_owned) {
        X86::restore_interrupts(flags);
        return true;
    }
    const uint32_t lvt = local_read(Timer::LvtTimer);
    const uint32_t divide = local_read(Timer::DivideConfig);
    const uint32_t initial = local_read(Timer::InitialCount);
    const uint32_t current = local_read(Timer::CurrentCount);
    const auto vector_idle = [](uint32_t vector) {
        const uint32_t bit = 1u << (vector % 32u);
        const uint32_t offset = (vector / 32u) * 0x10u;
        const uint32_t isr = local_read(Isr + offset);
        const uint32_t irr = local_read(Irr + offset);
        return isr != UINT32_MAX && irr != UINT32_MAX && !((isr | irr) & bit);
    };
    constexpr uint32_t NewVector = 0x40;
    // Legacy vector 0x20 may have a legitimate pending PIT interrupt.
    // Reject this snapshot rather than draining or acknowledging it here.
    if (!ApicTimerOwnership::eligible_for_explicit_takeover(lvt, divide, initial, current) ||
        !vector_idle(lvt & 0xffu) || !vector_idle(NewVector)) {
        X86::restore_interrupts(flags);
        return false;
    }
    // From here ownership is intentional and irreversible with respect to
    // the previous timer phase. The PIT remains the scheduler event source.
    local_write(Timer::InitialCount, 0);
    local_write(Timer::LvtTimer, Timer::encode_lvt(NewVector, true, false));
    if (!Timer::lvt_matches(Timer::encode_lvt(NewVector, true, false), local_read(Timer::LvtTimer)) ||
        local_read(Timer::InitialCount) != 0 || local_read(Timer::CurrentCount) != 0 ||
        local_read(Timer::DivideConfig) != divide) {
        // Establish a safe masked/stopped state before allowing PIT operation.
        local_write(Timer::LvtTimer, Timer::encode_lvt(NewVector, true, false));
        local_write(Timer::InitialCount, 0);
        if (!Timer::lvt_matches(Timer::encode_lvt(NewVector, true, false), local_read(Timer::LvtTimer)) ||
            local_read(Timer::InitialCount) != 0 || local_read(Timer::CurrentCount) != 0)
            fatal("[APIC-TIMER] SAFE STOP FAILED\r\n");
        X86::restore_interrupts(flags);
        log("[APIC-TIMER] TAKEOVER REJECTED; MASKED STOP RETAINED\r\n");
        return false;
    }
    if (!vector_idle(NewVector)) fatal("[APIC-TIMER] UNEXPECTED PENDING VECTOR\r\n");
    local_timer_owned = true;
    X86::restore_interrupts(flags);
    log("[APIC-TIMER] EXPLICIT OWNERSHIP ACQUIRED\r\n");
    log("[APIC-TIMER] LEGACY COUNTER STOPPED\r\n");
    log("[APIC-TIMER] MASKED ONE SHOT BASELINE READY\r\n");
    return true;
}

bool stop_timer_calibration() {
    namespace Timer = ApicTimerEncoding;
    if (!timer_owned()) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const uint32_t baseline = Timer::encode_lvt(0x40, true, false);
    local_write(Timer::LvtTimer, baseline);
    local_write(Timer::InitialCount, 0);
    if (!Timer::lvt_matches(baseline, local_read(Timer::LvtTimer)) ||
        local_read(Timer::InitialCount) != 0 ||
        local_read(Timer::CurrentCount) != 0)
        fatal("[APIC-TIMER] SAFE STOP FAILED\r\n");
    X86::restore_interrupts(flags);
    return true;
}

bool start_timer_calibration(uint32_t divisor) {
    namespace Timer = ApicTimerEncoding;
    if (!timer_owned() || !enabled(0) || one_shot_running || periodic_probe_running) return false;
    const uint32_t encoding = Timer::encode_divisor(divisor);
    if (encoding == Timer::Invalid) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const uint32_t baseline = Timer::encode_lvt(0x40, true, false);
    if (!Timer::lvt_matches(baseline, local_read(Timer::LvtTimer)) ||
        local_read(Timer::InitialCount) != 0 ||
        local_read(Timer::CurrentCount) != 0) {
        X86::restore_interrupts(flags);
        return false;
    }
    local_write(Timer::DivideConfig, encoding);
    if (local_read(Timer::DivideConfig) != encoding) {
        X86::restore_interrupts(flags);
        return false;
    }
    local_write(Timer::InitialCount, UINT32_MAX);
    const uint32_t current = local_read(Timer::CurrentCount);
    const bool valid = local_read(Timer::InitialCount) == UINT32_MAX && current != 0 &&
        Timer::lvt_matches(baseline, local_read(Timer::LvtTimer));
    if (!valid) stop_timer_calibration();
    X86::restore_interrupts(flags);
    return valid;
}
bool start_timer_periodic_probe(uint32_t divisor, uint32_t initial_count) {
    namespace Timer = ApicTimerEncoding;
    if (!timer_owned() || !enabled(0) || !initial_count || periodic_probe_running || one_shot_running) return false;
    const uint32_t divide = Timer::encode_divisor(divisor);
    if (divide == Timer::Invalid) return false;
    const auto flags = X86::save_and_disable_interrupts();
    constexpr uint32_t Vector = 0x40;
    const uint32_t baseline = Timer::encode_lvt(Vector, true, false);
    const uint32_t pending = local_read(Irr + 0x20);
    const uint32_t servicing = local_read(Isr + 0x20);
    if (!Timer::lvt_matches(baseline, local_read(Timer::LvtTimer)) ||
        local_read(Timer::InitialCount) != 0 || local_read(Timer::CurrentCount) != 0 ||
        pending == UINT32_MAX || servicing == UINT32_MAX || ((pending | servicing) & 1u)) {
        X86::restore_interrupts(flags);
        return false;
    }
    local_write(Timer::DivideConfig, divide);
    local_write(Timer::LvtTimer, Timer::encode_lvt(Vector, true, true));
    if (local_read(Timer::DivideConfig) != divide ||
        !Timer::lvt_matches(Timer::encode_lvt(Vector, true, true), local_read(Timer::LvtTimer))) {
        stop_timer_calibration();
        X86::restore_interrupts(flags);
        return false;
    }
    local_timer_delivered = 0;
    periodic_probe_running = true;
    local_write(Timer::LvtTimer, Timer::encode_lvt(Vector, false, true));
    local_write(Timer::InitialCount, initial_count);
    const bool valid = Timer::lvt_matches(Timer::encode_lvt(Vector, false, true), local_read(Timer::LvtTimer)) &&
        local_read(Timer::InitialCount) == initial_count && local_read(Timer::CurrentCount) != 0;
    if (!valid) {
        stop_timer_calibration();
        periodic_probe_running = false;
    }
    X86::restore_interrupts(flags);
    return valid;
}

bool stop_timer_periodic_probe() {
    if (!timer_owned() || !periodic_probe_running) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool stopped = stop_timer_calibration();
    periodic_probe_running = false;
    X86::restore_interrupts(flags);
    return stopped;
}

bool start_timer_one_shot(uint32_t divisor, uint32_t initial_count) {
    namespace Timer = ApicTimerEncoding;
    if (!initial_count || Timer::encode_divisor(divisor)==Timer::Invalid) return false;
    const auto flags=X86::save_and_disable_interrupts();
    constexpr uint32_t Vector=0x40;
    const uint32_t baseline=Timer::encode_lvt(Vector,true,false);
    if (!timer_owned() || !enabled(0) || periodic_probe_running || one_shot_running ||
        ClockEvent::backend()!=ClockEvent::Backend::Pit || one_shot_events==UINT64_MAX) {
        X86::restore_interrupts(flags);
        return false;
    }
    const uint32_t pending=local_read(Irr+0x20);
    const uint32_t servicing=local_read(Isr+0x20);
    if (pending==UINT32_MAX || servicing==UINT32_MAX || ((pending|servicing)&1u) ||
        !Timer::lvt_matches(baseline,local_read(Timer::LvtTimer)) ||
        local_read(Timer::InitialCount)!=0 || local_read(Timer::CurrentCount)!=0) {
        X86::restore_interrupts(flags);
        return false;
    }
    const uint32_t divide=Timer::encode_divisor(divisor);
    local_write(Timer::DivideConfig,divide);
    if (local_read(Timer::DivideConfig)!=divide) {
        X86::restore_interrupts(flags);
        return false;
    }
    one_shot_running=true;
    const uint32_t armed=Timer::encode_lvt(Vector,false,false);
    local_write(Timer::LvtTimer,armed);
    local_write(Timer::InitialCount,initial_count);
    const bool valid=Timer::lvt_matches(armed,local_read(Timer::LvtTimer)) &&
        local_read(Timer::InitialCount)==initial_count;
    if (!valid) {
        stop_timer_calibration();
        one_shot_running=false;
    }
    X86::restore_interrupts(flags);
    return valid;
}

bool stop_timer_one_shot() {
    const auto flags=X86::save_and_disable_interrupts();
    if (!timer_owned() || !one_shot_running || periodic_probe_running) {
        X86::restore_interrupts(flags);
        return false;
    }
    const bool stopped=stop_timer_calibration();
    one_shot_running=false;
    X86::restore_interrupts(flags);
    return stopped;
}

uint64_t one_shot_delivered() {
    const auto flags=X86::save_and_disable_interrupts();
    const uint64_t result=one_shot_events;
    X86::restore_interrupts(flags);
    return result;
}

bool handle_timer_interrupt() {
    if (!timer_owned()) return false;
    const uint32_t servicing = local_read(Isr + 0x20);
    if (servicing == UINT32_MAX) fatal("[APIC-TIMER] ISR READ FAILED\r\n");
    if (!(servicing & 1u)) return false;
    if (periodic_probe_running) ++local_timer_delivered;
    if (one_shot_running) {
        // Count every genuine delivery while armed. Do not hide duplicate
        // hardware interrupts from the single-shot acceptance checks.
        if (one_shot_events!=UINT64_MAX) ++one_shot_events;
    }
    // A late pending interrupt after masking must still receive EOI.
    local_write(Eoi, 0);
    return true;
}

uint64_t timer_delivered() {
    const auto flags = X86::save_and_disable_interrupts();
    const uint64_t result = local_timer_delivered;
    X86::restore_interrupts(flags);
    return result;
}

bool read_timer_register(uint32_t offset, uint32_t& value) {
    value = 0;
    if (!running || !local_base) return false;
    namespace Timer = ApicTimerEncoding;
    if (offset != Timer::LvtTimer && offset != Timer::InitialCount &&
        offset != Timer::CurrentCount && offset != Timer::DivideConfig) return false;
    const auto flags = X86::save_and_disable_interrupts();
    value = local_read(offset);
    X86::restore_interrupts(flags);
    return true;
}

bool set_enabled(uint8_t irq, bool enabled_value) {
    if (!running || irq >= 16 || !routes[irq].configured) return false;
    const auto flags = X86::save_and_disable_interrupts();
    auto& entry = routes[irq];
    auto value = entry.encoding;
    if (enabled_value) value.low &= ~ApicRedirectionMask;
    else value.low |= ApicRedirectionMask;
    const auto& controller = controllers[entry.route.controller_index];
    const uint32_t selector = *reinterpret_cast<const volatile uint32_t*>(controller.address);
    if (!write_entry(controller, entry.route.pin, value)) fatal("[IRQ] APIC ROUTE UPDATE FAILED\r\n");
    *reinterpret_cast<volatile uint32_t*>(controller.address) = selector & 0xffu;
    entry.encoding = value;
    X86::restore_interrupts(flags);
    return true;
}

bool enabled(uint8_t irq) {
    return running && irq < 16 && routes[irq].configured &&
           !(routes[irq].encoding.low & ApicRedirectionMask);
}

bool begin(uint32_t irq) {
    if (!running || irq >= 16) return false;
    const uint32_t vector = 32u + irq;
    const uint32_t isr = local_read(Isr + (vector / 32u) * 0x10u);
    if (isr == UINT32_MAX) fatal("[IRQ] APIC ISR READ FAILED\r\n");
    if (!(isr & (1u << (vector % 32u)))) return false;
    if (!routes[irq].configured) fatal("[IRQ] UNEXPECTED APIC VECTOR\r\n");
    ++counters[irq];
    return true;
}

void acknowledge(uint32_t irq) {
    if (running && irq < 16) local_write(Eoi, 0);
}

uint64_t delivered(uint8_t irq) {
    if (irq >= 16) return 0;
    const auto flags = X86::save_and_disable_interrupts();
    const uint64_t result = counters[irq];
    X86::restore_interrupts(flags);
    return result;
}

bool verify_timer() {
    if (!running) return true;
    const uint64_t before = delivered(0);
    const uint64_t ticks_before = Clock::ticks64();
    // Do not rely on timer deadlines or HLT before delivery is verified.
    for (uint32_t spin = 0; spin < 100000000u; ++spin) {
        if (delivered(0) - before >= 3 && Clock::ticks64() - ticks_before >= 3) {
            if (inb(0x21) != 0xff || inb(0xa1) != 0xff) fatal("[IRQ] PIC MASK LOST\r\n");
            log("[IRQ] APIC PIT DELIVERY PASS\r\n");
            return true;
        }
        asm volatile("pause" ::: "memory");
    }
    fatal("[IRQ] APIC PIT DELIVERY FAILED\r\n");
}

}
