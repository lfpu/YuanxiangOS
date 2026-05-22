// kernel/idt.cpp
#include "idt.h"
#include "port.h"

IDTEntry IDT::entries[256];
IDTDescriptor IDT::descriptor;
IRQHandler irq_handlers[16] = {0};

void register_irq_handler(uint8_t irq, IRQHandler handler) {
    if (irq < 16) {
        irq_handlers[irq] = handler;
    }
}

void IDT::set_gate(uint8_t num, uint32_t handler, uint16_t selector, uint8_t flags) {
    entries[num].offset_low  = handler & 0xFFFF;
    entries[num].selector    = selector;
    entries[num].zero        = 0;
    entries[num].type_attr   = flags;
    entries[num].offset_high = (handler >> 16) & 0xFFFF;
}

void IDT::remap_pic() {
    uint8_t mask1 = inb(0x21);
    uint8_t mask2 = inb(0xA1);

    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();  // 主PIC: IRQ 0-7 -> INT 32-39
    outb(0xA1, 0x28); io_wait();  // 从PIC: IRQ 8-15 -> INT 40-47
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();

    // 开启所有 IRQ
    outb(0x21, 0x00);
    outb(0xA1, 0x00);
}

void IDT::init() {
    descriptor.limit = sizeof(entries) - 1;
    descriptor.base  = (uint32_t)&entries;

    // 清零
    for (int i = 0; i < 256; i++) {
        set_gate(i, 0, 0, 0);
    }

    // 注册 ISR 0-15（异常）
    // 0x08 = 内核代码段选择子, 0x8E = 中断门(P=1, DPL=0, 32bit)
    set_gate(0,  (uint32_t)isr0,  0x08, 0x8E);
    set_gate(1,  (uint32_t)isr1,  0x08, 0x8E);
    set_gate(2,  (uint32_t)isr2,  0x08, 0x8E);
    set_gate(3,  (uint32_t)isr3,  0x08, 0x8E);
    set_gate(4,  (uint32_t)isr4,  0x08, 0x8E);
    set_gate(5,  (uint32_t)isr5,  0x08, 0x8E);
    set_gate(6,  (uint32_t)isr6,  0x08, 0x8E);
    set_gate(7,  (uint32_t)isr7,  0x08, 0x8E);
    set_gate(8,  (uint32_t)isr8,  0x08, 0x8E);
    set_gate(9,  (uint32_t)isr9,  0x08, 0x8E);
    set_gate(10, (uint32_t)isr10, 0x08, 0x8E);
    set_gate(11, (uint32_t)isr11, 0x08, 0x8E);
    set_gate(12, (uint32_t)isr12, 0x08, 0x8E);
    set_gate(13, (uint32_t)isr13, 0x08, 0x8E);
    set_gate(14, (uint32_t)isr14, 0x08, 0x8E);
    set_gate(15, (uint32_t)isr15, 0x08, 0x8E);

    // 重映射 PIC
    remap_pic();

    // 注册 IRQ 0-15 -> INT 32-47
    set_gate(32, (uint32_t)irq0,  0x08, 0x8E);
    set_gate(33, (uint32_t)irq1,  0x08, 0x8E);
    set_gate(34, (uint32_t)irq2,  0x08, 0x8E);
    set_gate(35, (uint32_t)irq3,  0x08, 0x8E);
    set_gate(36, (uint32_t)irq4,  0x08, 0x8E);
    set_gate(37, (uint32_t)irq5,  0x08, 0x8E);
    set_gate(38, (uint32_t)irq6,  0x08, 0x8E);
    set_gate(39, (uint32_t)irq7,  0x08, 0x8E);
    set_gate(40, (uint32_t)irq8,  0x08, 0x8E);
    set_gate(41, (uint32_t)irq9,  0x08, 0x8E);
    set_gate(42, (uint32_t)irq10, 0x08, 0x8E);
    set_gate(43, (uint32_t)irq11, 0x08, 0x8E);
    set_gate(44, (uint32_t)irq12, 0x08, 0x8E);
    set_gate(45, (uint32_t)irq13, 0x08, 0x8E);
    set_gate(46, (uint32_t)irq14, 0x08, 0x8E);
    set_gate(47, (uint32_t)irq15, 0x08, 0x8E);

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
extern "C" void isr_common_handler(Registers* regs) {
    // 简单处理：暂时什么都不做，避免崩溃
    (void)regs;
}

// ★ IRQ 处理函数
extern "C" void irq_common_handler(Registers* regs) {
    // 调用注册的处理函数
    uint32_t irq_no = regs->int_no;
    if (irq_no < 16 && irq_handlers[irq_no]) {
        irq_handlers[irq_no]();
    }

    // 发送 EOI（End of Interrupt）
    if (irq_no >= 8) {
        outb(0xA0, 0x20);  // 从PIC EOI
    }
    outb(0x20, 0x20);      // 主PIC EOI
}