#ifndef YUANXIANGOS_PLATFORM_IRQ_H
#define YUANXIANGOS_PLATFORM_IRQ_H

#include <stdint.h>
#include "../port.h"
#include "../arch/x86/interrupt_state.h"
#if defined(__x86_64__)
#include "apic_irq.h"
#endif

namespace YuanxiangOS::Platform {

// Initial interrupt-controller backend: cascaded 8259 PIC.
// CPU exception gates and scheduler interrupt frames remain owned by IDT.
class IrqController {
public:
    static constexpr uint8_t Timer = 0;
    static constexpr uint8_t Keyboard = 1;
    static constexpr uint8_t Cascade = 2;
    static constexpr uint8_t Mouse = 12;
    static constexpr uint8_t LegacyCount = 16;
    static constexpr uint8_t VectorBase = 32;

    static void initialize(bool mask_all) {
        const auto flags = X86::save_and_disable_interrupts();
        outb(0x21, 0xff);
        outb(0xa1, 0xff);
        outb(0x20, 0x11); io_wait();
        outb(0xa0, 0x11); io_wait();
        outb(0x21, VectorBase); io_wait();
        outb(0xa1, VectorBase + 8); io_wait();
        outb(0x21, 0x04); io_wait();
        outb(0xa1, 0x02); io_wait();
        outb(0x21, 0x01); io_wait();
        outb(0xa1, 0x01); io_wait();
        outb(0x21, mask_all ? 0xff : 0x00);
        outb(0xa1, mask_all ? 0xff : 0x00);
        X86::restore_interrupts(flags);
    }

    static bool set_enabled(uint8_t irq, bool enabled) {
#if defined(__x86_64__)
        if (ApicIrq::active()) return ApicIrq::set_enabled(irq, enabled);
#endif
        if (irq >= LegacyCount || irq == Cascade) return false;
        const auto flags = X86::save_and_disable_interrupts();
        const uint16_t port = irq < 8 ? 0x21 : 0xa1;
        const uint8_t bit = static_cast<uint8_t>(1u << (irq & 7u));
        const uint8_t current = inb(port);
        const uint8_t mask = enabled ? uint8_t(current & ~bit) : uint8_t(current | bit);
        outb(port, mask);
        if (irq >= 8) {
            const uint8_t master = inb(0x21);
            if (mask != 0xff) outb(0x21, uint8_t(master & ~0x04u));
            else outb(0x21, uint8_t(master | 0x04u));
        }
        X86::restore_interrupts(flags);
        return true;
    }

    static bool enabled(uint8_t irq) {
#if defined(__x86_64__)
        if (ApicIrq::active()) return ApicIrq::enabled(irq);
#endif
        if (irq >= LegacyCount) return false;
        const uint16_t port = irq < 8 ? 0x21 : 0xa1;
        return !(inb(port) & (1u << (irq & 7u)));
    }

    // IRQ7/IRQ15 may be spurious. In that case do not dispatch a driver
    // handler or acknowledge a nonexistent in-service interrupt.
    static bool begin(uint32_t irq) {
#if defined(__x86_64__)
        if (ApicIrq::active()) return ApicIrq::begin(irq);
#endif
        if (irq >= LegacyCount) return false;
        if (irq == 7) {
            outb(0x20, 0x0b);
            return (inb(0x20) & 0x80u) != 0;
        }
        if (irq == 15) {
            outb(0xa0, 0x0b);
            if (!(inb(0xa0) & 0x80u)) {
                outb(0x20, 0x20);
                return false;
            }
        }
        return true;
    }

    static void acknowledge(uint32_t irq) {
#if defined(__x86_64__)
        if (ApicIrq::active()) {
            ApicIrq::acknowledge(irq);
            return;
        }
#endif
        if (irq >= LegacyCount) return;
        if (irq >= 8) outb(0xa0, 0x20);
        outb(0x20, 0x20);
    }
};

}
#endif
