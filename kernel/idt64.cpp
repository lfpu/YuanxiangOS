// kernel/idt.cpp
#include "idt.h"
#include "port.h"
#include "process/process.h"
#include "mouse.h"

IDTEntry IDT::entries[256];
IDTDescriptor IDT::descriptor;
IRQHandler irq_handlers[16] = {0};

void register_irq_handler(uint8_t irq, IRQHandler handler) {
    if (irq < 16) {
        irq_handlers[irq] = handler;
        // Drivers register handlers only after preparing their hardware.
        const uint16_t port = irq < 8 ? 0x21 : 0xA1;
        const uint8_t bit = static_cast<uint8_t>(1u << (irq & 7u));
        uint8_t mask = inb(port);
        mask = handler ? static_cast<uint8_t>(mask & ~bit) : static_cast<uint8_t>(mask | bit);
        outb(port, mask);
        if (handler && irq >= 8) outb(0x21, inb(0x21) & ~0x04u);
    }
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
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);

    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();  // 主PIC: IRQ 0-7 -> INT 32-39
    outb(0xA1, 0x28); io_wait();  // 从PIC: IRQ 8-15 -> INT 40-47
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();

    // Mask all legacy IRQs until the corresponding drivers initialize.
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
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

    // Ring 3 control/syscall interrupt gate.
    set_gate(128, (uintptr_t)isr128, 0x08, 0xEE);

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
        return GraphOS::Process::Manager::handle_control_call(regs) ? 1u : 0u;
    }
    if ((regs->cs & 3u) == 3u && GraphOS::Process::Manager::handle_user_fault(regs)) return 1u;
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
    uint32_t irq_no = regs->int_no;
    const uint32_t previous_packet=irq_no==12?Mouse::packet_sequence():0;
    if (irq_no < 16 && irq_handlers[irq_no]) {
        irq_handlers[irq_no]();
    }

    // 发送 EOI（End of Interrupt）
    if (irq_no >= 8) {
        outb(0xA0, 0x20);  // 从PIC EOI
    }
    outb(0x20, 0x20);      // 主PIC EOI
    if (irq_no == 0 && GraphOS::Process::Manager::handle_timer(regs)) return 1u;
    // Return to the compositor only after a complete mouse packet and PIC EOI.
    if ((irq_no==1||(irq_no==12&&Mouse::packet_sequence()!=previous_packet)) &&
        GraphOS::Process::Manager::handle_input_preemption(regs)) return 1u;
    return 0u;
}