BITS 64
section .text

extern ap_user_dispatch64
extern ap_terminal_exception64

global ap_enter_user64
global ap_enter_preemptible_user64

; void ap_enter_user64(const UserContext64* context, uintptr_t* return_rsp)
; System V AMD64. Caller owns the private return slot, TSS RSP0 and IDT.
; The caller must validate all addresses and disable local interrupts.
; This fixture deliberately keeps IF clear in Ring3.
ap_enter_user64:
    mov ecx, 2
    jmp ap_enter_user_common64

; Dedicated preemption acceptance entry. All hardware sources must have
; been masked except the authorized private one-shot LAPIC timer.
ap_enter_preemptible_user64:
    mov ecx, 0x202
ap_enter_user_common64:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rsi], rsp
    mov rax, rdi
    push qword 0x23
    push qword [rax + 128]
    mov rdx, [rax + 136]
    and edx, 0x00000CD5
    or edx, ecx
    push rdx
    push qword 0x1b
    push qword [rax + 120]
    mov dx, 0x23
    mov ds, dx
    mov es, dx
    xor edx, edx
    mov fs, dx
    mov gs, dx
    mov r15, [rax + 0]
    mov r14, [rax + 8]
    mov r13, [rax + 16]
    mov r12, [rax + 24]
    mov r11, [rax + 32]
    mov r10, [rax + 40]
    mov r9, [rax + 48]
    mov r8, [rax + 56]
    mov rdi, [rax + 64]
    mov rsi, [rax + 72]
    mov rbp, [rax + 80]
    mov rbx, [rax + 88]
    mov rdx, [rax + 96]
    mov rcx, [rax + 104]
    mov rax, [rax + 112]
    iretq

%macro USER_TRAP 2
    global ap_user_vector%1
ap_user_vector%1:
    cli
%if %2 = 0
    push qword 0
%endif
    push qword %1
    jmp ap_user_common64
%endmacro

USER_TRAP 6, 0
USER_TRAP 7, 0
USER_TRAP 13, 1
USER_TRAP 14, 1
USER_TRAP 128, 0
USER_TRAP 226, 0

ap_user_common64:
    cld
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
    ; Reject unexpected kernel exceptions rather than resuming user state.
    cmp qword [rsp + 144], 0x1b
    jne ap_terminal_exception64
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov rdi, rsp
    and rsp, -16
    ; Dispatcher returns the validated current CPU's suspended kernel RSP.
    call ap_user_dispatch64
    test rax, rax
    jz ap_terminal_exception64
    mov rsp, rax
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
