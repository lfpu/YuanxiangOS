#include "device_irq.h"
#include "irq.h"
#include "apic_irq.h"
#include "pci.h"
#include "../idt.h"
#include "../port.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform::DeviceIrq {
namespace {
DeviceIrqRegistry registry;
DeviceIrqGuard guards[DeviceIrqLineCount];

void diagnostic(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

void diagnostic_value(const char* label, uint8_t value) {
    constexpr char digits[] = "0123456789abcdef";
    const char hex[] = {'0', 'x', digits[value >> 4], digits[value & 15u], 0};
    diagnostic(label);
    diagnostic(hex);
}

bool route_allowed(DeviceId owner, uint8_t line) {
    DeviceRecord record{};
    if (!devices().inspect(owner, record) || record.state != DeviceState::Active) {
        diagnostic("[DEVICE-IRQ] OWNER NOT ACTIVE\r\n");
        return false;
    }
    if (record.presence != DevicePresence::Present ||
        PCI::read16(record.pci, 0) != record.pci.vendor ||
        PCI::read16(record.pci, 2) != record.pci.device) {
        diagnostic("[DEVICE-IRQ] OWNER IDENTITY UNAVAILABLE\r\n");
        return false;
    }
    const uint8_t pin = PCI::read8(record.pci, 0x3d);
    const uint8_t assigned_line = PCI::read8(record.pci, 0x3c);
    diagnostic("[DEVICE-IRQ] ROUTE");
    diagnostic_value(" bus=", record.pci.bus);
    diagnostic_value(" slot=", record.pci.slot);
    diagnostic_value(" function=", record.pci.function);
    diagnostic_value(" line=", assigned_line);
    diagnostic_value(" pin=", pin);
    diagnostic_value(" ELCR0=", inb(0x4d0));
    diagnostic_value(" ELCR1=", inb(0x4d1));
    diagnostic("\r\n");
    if (ApicIrq::active()) {
        diagnostic("[DEVICE-IRQ] APIC PCI ROUTE UNSUPPORTED\r\n");
        return false;
    }
    if (!DeviceIrqRegistry::eligible_line(line)) {
        diagnostic("[DEVICE-IRQ] IRQ LINE NOT ELIGIBLE\r\n");
        return false;
    }
    if (irq_handlers[line]) {
        diagnostic("[DEVICE-IRQ] DEDICATED HANDLER CONFLICT\r\n");
        return false;
    }
    if (!pin || pin > 4 || assigned_line != line) {
        diagnostic("[DEVICE-IRQ] INVALID PCI LINE OR PIN\r\n");
        return false;
    }
    // PCI INTx is level-triggered. Never change ELCR to force acceptance.
    const uint8_t elcr = inb(line < 8 ? 0x4d0 : 0x4d1);
    if (!(elcr & (1u << (line & 7u)))) {
        diagnostic("[DEVICE-IRQ] FIRMWARE LEVEL ROUTE UNAVAILABLE\r\n");
        return false;
    }
    diagnostic("[DEVICE-IRQ] PIC LEVEL ROUTE VALIDATED\r\n");
    return true;
}
}

bool subscribe(DeviceId owner, uint8_t line, DeviceIrqHandler handler, void* context) {
    const auto flags = X86::save_and_disable_interrupts();
    bool ok = false;
    if (DeviceIrqRegistry::eligible_line(line) &&
        guards[line].fault() != DeviceIrqFault::None) {
        diagnostic("[DEVICE-IRQ] QUARANTINED ROUTE REJECTED\r\n");
    } else if (route_allowed(owner, line)) {
        const bool first = registry.count(line) == 0;
        if ((!first || !IrqController::enabled(line)) && registry.subscribe(line, owner, handler, context)) {
            ok = !first || IrqController::set_enabled(line, true);
            if (!ok) registry.unsubscribe(line, owner);
        }
    }
    X86::restore_interrupts(flags);
    return ok;
}

bool unsubscribe(DeviceId owner, uint8_t line) {
    const auto flags = X86::save_and_disable_interrupts();
    bool ok = registry.unsubscribe(line, owner);
    if (ok && !registry.count(line)) ok = IrqController::set_enabled(line, false);
    X86::restore_interrupts(flags);
    return ok;
}

uint8_t subscribers(uint8_t line) {
    const auto flags = X86::save_and_disable_interrupts();
    const auto result = registry.count(line);
    X86::restore_interrupts(flags);
    return result;
}

DeviceIrqStats stats(uint8_t line) {
    const auto flags = X86::save_and_disable_interrupts();
    const auto result = registry.stats(line);
    X86::restore_interrupts(flags);
    return result;
}

DeviceIrqFault fault(uint8_t line) {
    const auto flags = X86::save_and_disable_interrupts();
    const auto result = DeviceIrqRegistry::eligible_line(line)
        ? guards[line].fault() : DeviceIrqFault::None;
    X86::restore_interrupts(flags);
    return result;
}

void service_checkpoint() {
    const auto flags = X86::save_and_disable_interrupts();
    for (uint8_t line = 0; line < DeviceIrqLineCount; ++line)
        guards[line].service_checkpoint();
    X86::restore_interrupts(flags);
}

void dispatch(uint8_t line) {
    if (!registry.count(line)) return;
    auto& guard = guards[line];
    if (guard.fault() != DeviceIrqFault::None) {
        // Never invoke a quarantined device callback again.
        IrqController::set_enabled(line, false);
        return;
    }
    const bool claimed = registry.dispatch(line);
    if (guard.observe(claimed) != DeviceIrqFault::None) {
        // Mask before EOI to prevent level-triggered immediate re-entry.
        // IDT still owns the controller acknowledgement. No serial I/O,
        // allocation, driver teardown or blocking is permitted here.
        IrqController::set_enabled(line, false);
    }
}

}
