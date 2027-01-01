// kernel/idt.cpp
#include "idt.h"
#include "platform/clock_event.h"
#include "platform/apic_timer.h"
#if defined(YUANXIANGOS_SERVICE_MANAGER)
#include "services/watchdog_service.h"
#endif
#include "platform/irq.h"
#include "platform/device_irq.h"
#include "platform/msi_irq.h"
#include "port.h"
#include "process/process.h"
#include "mouse.h"

extern "C" void apic_spurious_entry();
extern "C" void apic_timer_entry();
extern "C" const uintptr_t msi_entry_table[YuanxiangOS::Platform::Msi::VectorCount];

IDTEntry IDT::entries[256];
IDTDescriptor IDT::descriptor;
IRQHandler irq_handlers[16] = {0};

void register_irq_handler(uint8_t irq, IRQHandler handler) {
    using YuanxiangOS::Platform::IrqController;
    if (irq >= IrqController::LegacyCount || irq == IrqController::Cascade) return;
    const auto flags = YuanxiangOS::X86::save_and_disable_interrupts();
    // Dedicated legacy handlers must not replace a shared device route.
    if (YuanxiangOS::Platform::DeviceIrq::subscribers(irq) ||
        YuanxiangOS::Platform::DeviceIrq::fault(irq) != YuanxiangOS::Platform::DeviceIrqFault::None) {
        YuanxiangOS::X86::restore_interrupts(flags);
        return;
    }
    irq_handlers[irq] = handler;
    IrqController::set_enabled(irq, handler != nullptr);
    YuanxiangOS::X86::restore_interrupts(flags);
}

void IDT::set_gate(uint8_t num, uintptr_t handler, uint16_t selector, uint8_t flags) {
    auto& gate = entries[num];
    gate.offset_low = static_cast<uint16_t>(handler);
    gate.selector = selector;
    gate.ist = (num == 8 && handler) ? 1 : 0;
    gate.type_attr = flags;
    gate.offset_middle = static_cast<uint16_t>(handler >> 16);
    gate.offset_high = static_cast<uint32_t>(handler >> 32);
    gate.reserved = 0;
}

void IDT::remap_pic() {
    YuanxiangOS::Platform::IrqController::initialize(true);
}

void IDT::init() {
    descriptor.limit = sizeof(entries) - 1;
    descriptor.base  = (uintptr_t)&entries;

    // 清零
    for (int i = 0; i < 256; i++) {
        set_gate(i, 0, 0, 0);
    }

    // CPU exceptions 0-31: native 64-bit interrupt gates.
    // Selector 0x08, present, DPL0; vector 8 uses IST1.
    set_gate(0,  (uintptr_t)isr0,  0x08, 0x8E);
    set_gate(1,  (uintptr_t)isr1,  0x08, 0x8E);
    set_gate(2,  (uintptr_t)isr2,  0x08, 0x8E);
    set_gate(3,  (uintptr_t)isr3,  0x08, 0x8E);
    set_gate(4,  (uintptr_t)isr4,  0x08, 0x8E);
    set_gate(5,  (uintptr_t)isr5,  0x08, 0x8E);
    set_gate(6,  (uintptr_t)isr6,  0x08, 0x8E);
    set_gate(7,  (uintptr_t)isr7,  0x08, 0x8E);
    set_gate(8,  (uintptr_t)isr8,  0x08, 0x8E);
    set_gate(9,  (uintptr_t)isr9,  0x08, 0x8E);
    set_gate(10, (uintptr_t)isr10, 0x08, 0x8E);
    set_gate(11, (uintptr_t)isr11, 0x08, 0x8E);
    set_gate(12, (uintptr_t)isr12, 0x08, 0x8E);
    set_gate(13, (uintptr_t)isr13, 0x08, 0x8E);
    set_gate(14, (uintptr_t)isr14, 0x08, 0x8E);
    set_gate(15, (uintptr_t)isr15, 0x08, 0x8E);
    set_gate(16, (uintptr_t)isr16, 0x08, 0x8E);
    set_gate(17, (uintptr_t)isr17, 0x08, 0x8E);
    set_gate(18, (uintptr_t)isr18, 0x08, 0x8E);
    set_gate(19, (uintptr_t)isr19, 0x08, 0x8E);
    set_gate(20, (uintptr_t)isr20, 0x08, 0x8E);
    set_gate(21, (uintptr_t)isr21, 0x08, 0x8E);
    set_gate(22, (uintptr_t)isr22, 0x08, 0x8E);
    set_gate(23, (uintptr_t)isr23, 0x08, 0x8E);
    set_gate(24, (uintptr_t)isr24, 0x08, 0x8E);
    set_gate(25, (uintptr_t)isr25, 0x08, 0x8E);
    set_gate(26, (uintptr_t)isr26, 0x08, 0x8E);
    set_gate(27, (uintptr_t)isr27, 0x08, 0x8E);
    set_gate(28, (uintptr_t)isr28, 0x08, 0x8E);
    set_gate(29, (uintptr_t)isr29, 0x08, 0x8E);
    set_gate(30, (uintptr_t)isr30, 0x08, 0x8E);
    set_gate(31, (uintptr_t)isr31, 0x08, 0x8E);

    // 重映射 PIC
    remap_pic();

    // 注册 IRQ 0-15 -> INT 32-47
    set_gate(32, (uintptr_t)irq0,  0x08, 0x8E);
    set_gate(33, (uintptr_t)irq1,  0x08, 0x8E);
    set_gate(34, (uintptr_t)irq2,  0x08, 0x8E);
    set_gate(35, (uintptr_t)irq3,  0x08, 0x8E);
    set_gate(36, (uintptr_t)irq4,  0x08, 0x8E);
    set_gate(37, (uintptr_t)irq5,  0x08, 0x8E);
    set_gate(38, (uintptr_t)irq6,  0x08, 0x8E);
    set_gate(39, (uintptr_t)irq7,  0x08, 0x8E);
    set_gate(40, (uintptr_t)irq8,  0x08, 0x8E);
    set_gate(41, (uintptr_t)irq9,  0x08, 0x8E);
    set_gate(42, (uintptr_t)irq10, 0x08, 0x8E);
    set_gate(43, (uintptr_t)irq11, 0x08, 0x8E);
    set_gate(44, (uintptr_t)irq12, 0x08, 0x8E);
    set_gate(45, (uintptr_t)irq13, 0x08, 0x8E);
    set_gate(46, (uintptr_t)irq14, 0x08, 0x8E);
    set_gate(47, (uintptr_t)irq15, 0x08, 0x8E);

    // Message interrupt gates are kernel-only and never overlap legacy
    // IRQs, CPU exceptions, Local APIC timer or the user syscall gate.
    for (uint8_t i = 0; i < YuanxiangOS::Platform::Msi::VectorCount; ++i)
        set_gate(YuanxiangOS::Platform::Msi::FirstVector + i,
                 reinterpret_cast<uintptr_t>(msi_entry_table) + msi_entry_table[i],
                 0x08, 0x8E);

    // Ring 3 control/syscall interrupt gate.
    set_gate(128, (uintptr_t)isr128, 0x08, 0xEE);
    set_gate(255, (uintptr_t)apic_spurious_entry, 0x08, 0x8E);
    set_gate(YuanxiangOS::Platform::ClockEvent::LocalApicVector, (uintptr_t)apic_timer_entry, 0x08, 0x8E);

    // 加载 IDT
    asm volatile("lidt %0" : : "m"(descriptor));
}

void IDT::enable_interrupts() {
    asm volatile("sti");
}

void IDT::disable_interrupts() {
    asm volatile("cli");
}

// ★ ISR 处理函数
extern "C" uint32_t isr_common_handler(Registers* regs) {
    if (regs->int_no == 128) {
        return YuanxiangOS::Process::Manager::handle_control_call(regs) ? 1u : 0u;
    }
    if ((regs->cs & 3u) == 3u && YuanxiangOS::Process::Manager::handle_user_fault(regs)) return 1u;
    // Until process isolation is available, CPU exceptions are fatal.
    // Returning to a faulting instruction can otherwise cause an infinite loop.
    auto serial = [](const char* text) {
        while (*text) {
            for (uint32_t i = 0; i < 100000u; ++i) {
                if (inb(0x3FD) & 0x20u) {
                    outb(0x3F8, static_cast<uint8_t>(*text));
                    break;
                }
            }
            ++text;
        }
    };
    auto hex = [&serial](uint64_t value) {
        char buffer[19] = {'0', 'x'};
        const char* digits = "0123456789ABCDEF";
        for (uint32_t i = 0; i < 16; ++i)
            buffer[2 + i] = digits[(value >> (60 - i * 4)) & 15u];
        buffer[18] = 0;
        serial(buffer);
    };
    serial("[CPU] EXCEPTION FAILED vector=");
    hex(regs->int_no);
    serial(" error=");
    hex(regs->err_code);
    serial(" rip=");
    hex(regs->rip);
    serial(" cs=");
    hex(regs->cs);
    if (regs->int_no == 14) {
        uintptr_t address;
        asm volatile("mov %%cr2, %0" : "=r"(address));
        serial(" cr2=");
        hex(address);
    }
    serial("\r\n");
    while (true) asm volatile("cli; hlt");
}

// ★ IRQ 处理函数
extern "C" uint32_t irq_common_handler(Registers* regs) {
    // 调用注册的处理函数
    const uint32_t irq_no = regs->int_no;
    using YuanxiangOS::Platform::IrqController;
    namespace ClockEvent = YuanxiangOS::Platform::ClockEvent;
    if (irq_no == ClockEvent::LocalApicVector) {
        // Acknowledge a genuine Local APIC timer interrupt before any
        // scheduler context transition. Never dispatch a legacy IRQ handler.
        if (!YuanxiangOS::Platform::ApicIrq::handle_timer_interrupt()) return 0u;
        if (ClockEvent::on_interrupt(ClockEvent::Backend::LocalApic) &&
            YuanxiangOS::Process::Manager::handle_timer(regs)) return 1u;
        return 0u;
    }
    if (YuanxiangOS::Platform::Msi::valid_vector(irq_no)) {
        YuanxiangOS::Platform::MsiIrq::dispatch(static_cast<uint8_t>(irq_no));
        return 0u;
    }
    if (!IrqController::begin(irq_no)) return 0u;
    const bool scheduler_tick = irq_no == IrqController::Timer &&
        ClockEvent::on_interrupt(ClockEvent::Backend::Pit);
    const uint32_t previous_packet=irq_no==IrqController::Mouse?Mouse::packet_sequence():0;
    if (irq_handlers[irq_no]) irq_handlers[irq_no]();
    YuanxiangOS::Platform::DeviceIrq::dispatch(static_cast<uint8_t>(irq_no));
    IrqController::acknowledge(irq_no);
    if (irq_no == IrqController::Timer) {
        YuanxiangOS::Platform::ApicTimer::on_pit_watchdog();
#if defined(YUANXIANGOS_SERVICE_MANAGER)
        YuanxiangOS::Services::Watchdog::on_pit_interrupt();
#endif
    }
    // One-shot diagnostics prove real input IRQ delivery through Local APIC.
    if (YuanxiangOS::Platform::ApicIrq::active() && (irq_no == 1 || irq_no == 12)) {
        static bool keyboard_reported = false;
        static bool mouse_reported = false;
        bool& reported = irq_no == 1 ? keyboard_reported : mouse_reported;
        const bool complete = irq_no == 1 || Mouse::packet_sequence() != previous_packet;
        if (!reported && complete) {
            reported = true;
            const char* text = irq_no == 1 ? "[IRQ] APIC KEYBOARD DELIVERY PASS\r\n" : "[IRQ] APIC MOUSE PACKET DELIVERY PASS\r\n";
            while (*text) {
                unsigned spin = 0;
                while (!(inb(0x3fd) & 0x20u) && spin < 1000u) ++spin;
                if (spin == 1000u) break;
                outb(0x3f8, static_cast<uint8_t>(*text++));
            }
        }
    }
    if (scheduler_tick && YuanxiangOS::Process::Manager::handle_timer(regs)) return 1u;
    // Return to the compositor only after a complete mouse packet and PIC EOI.
    if ((irq_no==1||(irq_no==12&&Mouse::packet_sequence()!=previous_packet)) &&
        YuanxiangOS::Process::Manager::handle_input_preemption(regs)) return 1u;
    return 0u;
}