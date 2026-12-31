; Cooperative integer context switch, SysV AMD64.
; Caller owns both contexts and establishes IRQ exclusion.
; No global state, CR3 changes, SIMD use or interrupt manipulation.
BITS 64
DEFAULT REL
section .text

; void scheduler_context_switch64(uintptr_t* outgoing_rsp,
;                                 uintptr_t incoming_rsp);
; Saved frame: r15,r14,r13,r12,rbx,rbp,rip (56 bytes).
global scheduler_context_switch64
scheduler_context_switch64:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rdi], rsp
    mov rsp, rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    cld
    ret

; Initial frame supplies entry in R12 and argument in R13.
; Initial stack top is 16-byte aligned. RET enters this trampoline
; with RSP aligned to 16 bytes, suitable for the following CALL.
; The entry must explicitly return control to its scheduler.
global scheduler_context_entry64
scheduler_context_entry64:
    mov rdi, r13
    call r12
    ud2

section .note.GNU-stack noalloc noexec nowrite progbits
