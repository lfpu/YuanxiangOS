BITS 64
section .rodata align=16

global ap_fpu_preempt_program_start
global ap_fpu_preempt_program_after_inc
global ap_fpu_preempt_program_after_xor
global ap_fpu_preempt_program_after_mov
global ap_fpu_preempt_program_end

; Non-yielding Ring3 integer and SSE workload.
; XMM0 initially contains a trusted nonzero pattern. Each iteration
; XORs it with the persistent XMM15 pattern. XMM1-XMM15 and all eight
; x87 values remain live across asynchronous interrupts and migration.
; The interrupted RIP determines whether this iteration has applied XOR.
ap_fpu_preempt_program_start:
    inc rax
ap_fpu_preempt_program_after_inc:
    pxor xmm0, xmm15
ap_fpu_preempt_program_after_xor:
    mov rbx, rax
ap_fpu_preempt_program_after_mov:
    jmp ap_fpu_preempt_program_start
ap_fpu_preempt_program_end:

section .note.GNU-stack noalloc noexec nowrite progbits
