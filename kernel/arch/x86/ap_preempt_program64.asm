BITS 64
section .rodata align=16

global ap_preempt_program_start
global ap_preempt_program_end
global ap_preempt_program_loop
global ap_preempt_program_after_inc

; Non-yielding position-independent Ring3 workload.
; At loop entry RBX equals RAX. Between INC and MOV, RBX equals RAX-1.
; At every instruction boundary the expected register invariant is known.
; No INT, syscall, HLT or voluntary scheduling operation.
ap_preempt_program_start:
ap_preempt_program_loop:
    inc rax
ap_preempt_program_after_inc:
    mov rbx, rax
    jmp ap_preempt_program_loop
ap_preempt_program_end:

section .note.GNU-stack noalloc noexec nowrite progbits
