// kernel/idt.h
#ifndef IDT_H
#define IDT_H

#include <stdint.h>

#if defined(__x86_64__)
#include "arch/x86/interrupt_frame64.h"
using IDTEntry = GraphOS::X86::InterruptGate64;
using IDTDescriptor = GraphOS::X86::InterruptTablePointer64;
using Registers = GraphOS::X86::InterruptFrame64;
#else
// IDT 条目结构
struct IDTEntry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  zero;
    uint8_t  type_attr;
    uint16_t offset_high;
} __attribute__((packed));

// IDT 描述符
struct IDTDescriptor {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

// ★ 中断时压栈的寄存器结构（必须和汇编 push 顺序完全匹配）
struct Registers {
    uint32_t gs, fs, es, ds;                          // push ds/es/fs/gs
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax; // pusha
    uint32_t int_no, err_code;                        // push 的中断号和错误码
    uint32_t eip, cs, eflags, useresp, ss;            // CPU 自动压栈
} __attribute__((packed));

#endif

class IDT {
public:
    static void init();
    static void set_gate(uint8_t num, uintptr_t handler, uint16_t selector, uint8_t flags);
    static void remap_pic();
    static void enable_interrupts();
    static void disable_interrupts();

private:
    static IDTEntry entries[256];
    static IDTDescriptor descriptor;
};

// IRQ 处理函数类型
typedef void (*IRQHandler)(void);
extern IRQHandler irq_handlers[16];

void register_irq_handler(uint8_t irq, IRQHandler handler);

// ★ 汇编调用的 C 函数（参数是寄存器结构体指针）
extern "C" {
    uint32_t isr_common_handler(Registers* regs);
    uint32_t irq_common_handler(Registers* regs);
    void isr128();

    void isr0();  void isr1();  void isr2();  void isr3();
    void isr4();  void isr5();  void isr6();  void isr7();
    void isr8();  void isr9();  void isr10(); void isr11();
    void isr12(); void isr13(); void isr14(); void isr15();
    void isr16(); void isr17(); void isr18(); void isr19();
    void isr20(); void isr21(); void isr22(); void isr23();
    void isr24(); void isr25(); void isr26(); void isr27();
    void isr28(); void isr29(); void isr30(); void isr31();

    void irq0();  void irq1();  void irq2();  void irq3();
    void irq4();  void irq5();  void irq6();  void irq7();
    void irq8();  void irq9();  void irq10(); void irq11();
    void irq12(); void irq13(); void irq14(); void irq15();
}

#endif