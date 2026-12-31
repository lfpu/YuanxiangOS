; Restricted SMP acceptance interrupt entries.
; Preserve every general-purpose register, establish SysV stack alignment,
; and return through the architectural interrupt frame. No scheduler entry.
BITS 64
section .text

extern smp_runtime_interrupt_dispatch64

%macro RUNTIME_ENTRY 2
 global %1
 %1:
    push rax
    push rcx
    push rdx
    push rbx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    mov r12, rsp
    and rsp, -16
    cld
    mov edi, %2
    call smp_runtime_interrupt_dispatch64
    mov rsp, r12
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    pop rdx
    pop rcx
    pop rax
    iretq
%endmacro

RUNTIME_ENTRY ap_runtime_probe_entry64, 0xE0
RUNTIME_ENTRY ap_runtime_tlb_entry64, 0xE1

; A genuine Local APIC spurious interrupt does not require EOI.
global ap_runtime_spurious_entry64
ap_runtime_spurious_entry64:
    iretq

section .note.GNU-stack noalloc noexec nowrite progbits
