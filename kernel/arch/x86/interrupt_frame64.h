#ifndef YUANXIANGOS_INTERRUPT_FRAME64_H
#define YUANXIANGOS_INTERRUPT_FRAME64_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS {
namespace X86 {

// Must match the assembly push order exactly. In 64-bit mode the CPU
// interrupt frame includes RIP, CS, RFLAGS, RSP and SS.
struct InterruptFrame64 {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t int_no, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
};

struct UserContext64 {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t rip, rsp, rflags;
};

struct __attribute__((packed)) InterruptGate64 {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attr;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
};

struct __attribute__((packed)) InterruptTablePointer64 {
    uint16_t limit;
    uint64_t base;
};

static_assert(sizeof(InterruptFrame64) == 176, "x86-64 interrupt frame size");
static_assert(offsetof(InterruptFrame64, rax) == 112, "RAX offset");
static_assert(offsetof(InterruptFrame64, int_no) == 120, "Interrupt vector offset");
static_assert(offsetof(InterruptFrame64, err_code) == 128, "Error code offset");
static_assert(offsetof(InterruptFrame64, rip) == 136, "Interrupt RIP offset");
static_assert(offsetof(InterruptFrame64, rsp) == 160, "Interrupt RSP offset");
static_assert(sizeof(UserContext64) == 144, "Native user context size");
static_assert(offsetof(UserContext64, rip) == 120, "User RIP offset");
static_assert(offsetof(UserContext64, rsp) == 128, "User RSP offset");
static_assert(offsetof(UserContext64, rflags) == 136, "User RFLAGS offset");
static_assert(sizeof(InterruptGate64) == 16, "Long Mode IDT gate size");
static_assert(sizeof(InterruptTablePointer64) == 10, "Long Mode IDTR size");

}
}

#endif
