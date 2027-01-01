#ifndef YUANXIANGOS_X86_INTERRUPT_STATE_H
#define YUANXIANGOS_X86_INTERRUPT_STATE_H

#include <stdint.h>

#if !defined(__x86_64__)
#error YuanxiangOS kernel requires native AMD64
#endif

namespace YuanxiangOS {
namespace X86 {

using InterruptFlags = uintptr_t;
static_assert(sizeof(InterruptFlags) == 8, "AMD64 interrupt flags width");

inline InterruptFlags save_and_disable_interrupts() {
    InterruptFlags flags;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory", "cc");
    return flags;
}

inline void restore_interrupts(InterruptFlags flags) {
    asm volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
}

}
}

#endif
