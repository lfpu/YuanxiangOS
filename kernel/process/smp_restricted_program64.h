#ifndef YUANXIANGOS_PROCESS_SMP_RESTRICTED_PROGRAM64_H
#define YUANXIANGOS_PROCESS_SMP_RESTRICTED_PROGRAM64_H

#include <stdint.h>
#include "../arch/x86/ap_preempt_context64.h"

namespace YuanxiangOS::Process::RestrictedProgram64 {

// Non-yielding integer and Legacy SSE program. Hardware timer delivery
// is the only supported way to suspend this program. No service syscall.
// 0: inc rax; 3: pxor xmm0,xmm15; 8: mov rbx,rax; 11: jmp 0.
inline constexpr uint8_t Program[]={0x48,0xff,0xc0,0x66,0x41,0x0f,0xef,0xc7,0x48,0x89,0xc3,0xeb,0xf3};
constexpr uintptr_t AfterInc=3;
constexpr uintptr_t AfterXor=8;
constexpr uintptr_t AfterMov=11;
constexpr uint64_t Seed=0x47524150484d4752ULL;
constexpr uint64_t InterruptFlag=1ULL<<9;
static_assert(sizeof(Program)==13);
static_assert(13+static_cast<int8_t>(Program[12])==0);

inline X86::UserContext64 initial(uintptr_t code,uintptr_t stack) noexcept {
    return {Seed^15,Seed^14,Seed^13,Seed^12,Seed^11,Seed^10,Seed^9,Seed^8,
            Seed^7,Seed^6,Seed^5,0,Seed^3,Seed^2,0,code,stack,0x202};
}

inline bool capture(const X86::InterruptFrame64& frame,
                    const X86::UserContext64& previous,
                    uintptr_t code,uintptr_t stack_bottom,uintptr_t stack_top,
                    X86::UserContext64& result) noexcept {
    X86::UserContext64 saved{};
    if (!X86::ApPreemptContext64::capture(frame,saved,code,code+sizeof(Program),
                                        stack_bottom,stack_top)) return false;
const bool before_mov=saved.rip==code+AfterInc || saved.rip==code+AfterXor;
if ((saved.rip!=code && saved.rip!=code+AfterInc && saved.rip!=code+AfterXor && saved.rip!=code+AfterMov) ||
saved.rsp!=previous.rsp || saved.rax<previous.rax ||
(before_mov && !saved.rax) ||
saved.rbx!=(before_mov ? saved.rax-1 : saved.rax) ||
        saved.r15!=(Seed^15) || saved.r14!=(Seed^14) || saved.r13!=(Seed^13) ||
        saved.r12!=(Seed^12) || saved.r11!=(Seed^11) || saved.r10!=(Seed^10) ||
        saved.r9!=(Seed^9) || saved.r8!=(Seed^8) || saved.rdi!=(Seed^7) ||
        saved.rsi!=(Seed^6) || saved.rbp!=(Seed^5) || saved.rdx!=(Seed^3) ||
        saved.rcx!=(Seed^2)) return false;
    result=saved;
    return true;
}

}
#endif
