#ifndef GRAPHOS_X86_INTERRUPT_STATE_H
#define GRAPHOS_X86_INTERRUPT_STATE_H

#include <stdint.h>

namespace GraphOS {
namespace X86 {

using InterruptFlags = uintptr_t;

inline InterruptFlags save_and_disable_interrupts() {
    InterruptFlags flags;
#if defined(__x86_64__)
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory", "cc");
#elif defined(__i386__)
    asm volatile("pushfl; popl %0; cli" : "=r"(flags) :: "memory", "cc");
#else
#error Unsupported GraphOS architecture
#endif
    return flags;
}

inline void restore_interrupts(InterruptFlags flags) {
#if defined(__x86_64__)
    asm volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
#else
    asm volatile("pushl %0; popfl" :: "r"(flags) : "memory", "cc");
#endif
}

}
}

#endif
