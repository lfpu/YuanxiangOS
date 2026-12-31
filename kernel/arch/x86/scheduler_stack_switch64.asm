; Restricted cooperative kernel stack switch for scheduler acceptance.
; No global saved RSP, no user ABI changes, no interrupt state changes.
BITS 64
DEFAULT REL
section .text

; uint64_t scheduler_stack_call64(uintptr_t stack_top,
;                                 uint64_t (*entry)(void*, uintptr_t),
;                                 void* argument)
; SysV: RDI=stack_top, RSI=entry, RDX=argument.
; Caller independently validates stack ownership, mappings and IRQ exclusion.
; Callback receives argument and the suspended scheduler frame address.
global scheduler_stack_call64
scheduler_stack_call64:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov r12, rsp
    mov r13, rsi
    mov rsp, rdi
    mov rdi, rdx
    mov rsi, r12
    cld
    call r13
    mov rsp, r12
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
