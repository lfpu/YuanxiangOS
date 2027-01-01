; Native YuanxiangOS x86-64 interrupt and process execution boundary.
BITS 64
DEFAULT REL

extern isr_common_handler
extern irq_common_handler
extern process_arm_return64
extern process_consume_return64

section .text

%macro PUSH_REGISTERS 0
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
%endmacro

%macro POP_REGISTERS 0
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
%endmacro

%macro ISR_NO_ERR 1
global isr%1
isr%1:
    push qword 0
    push qword %1
    jmp isr_common64
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push qword %1
    jmp isr_common64
%endmacro

ISR_NO_ERR 0
ISR_NO_ERR 1
ISR_NO_ERR 2
ISR_NO_ERR 3
ISR_NO_ERR 4
ISR_NO_ERR 5
ISR_NO_ERR 6
ISR_NO_ERR 7
ISR_ERR 8
ISR_NO_ERR 9
ISR_ERR 10
ISR_ERR 11
ISR_ERR 12
ISR_ERR 13
ISR_ERR 14
ISR_NO_ERR 15
ISR_NO_ERR 16
ISR_ERR 17
ISR_NO_ERR 18
ISR_NO_ERR 19
ISR_NO_ERR 20
ISR_ERR 21
ISR_NO_ERR 22
ISR_NO_ERR 23
ISR_NO_ERR 24
ISR_NO_ERR 25
ISR_NO_ERR 26
ISR_NO_ERR 27
ISR_NO_ERR 28
ISR_ERR 29
ISR_ERR 30
ISR_NO_ERR 31
ISR_NO_ERR 128

; Local APIC spurious interrupt has no in-service bit and needs no EOI.
global apic_spurious_entry
apic_spurious_entry:
    iretq

%macro IRQ 1
global irq%1
irq%1:
    push qword 0
    push qword %1
    jmp irq_common64
%endmacro

%assign irq_number 0
%rep 16
    IRQ irq_number
    %assign irq_number irq_number+1
%endrep

; Dedicated message interrupt vectors 0x50-0x5f.
; Preserve the existing native interrupt frame and register ABI.
%macro MSI_ENTRY 1
 global msi_entry%1
 msi_entry%1:
    push qword 0
    push qword %1
    jmp irq_common64
%endmacro

%assign msi_vector 80
%rep 16
    MSI_ENTRY msi_vector
    %assign msi_vector msi_vector+1
%endrep

align 8
global msi_entry_table
msi_entry_table:
%macro MSI_POINTER 1
    dq msi_entry%1 - msi_entry_table
%endmacro
%assign msi_vector 80
%rep 16
    MSI_POINTER msi_vector
    %assign msi_vector msi_vector+1
%endrep

section .text

; Dedicated Local APIC timer vector 0x40.
; Preserve the existing interrupt frame and process-return ABI.
global apic_timer_entry
apic_timer_entry:
    push qword 0
    push qword 0x40
    jmp irq_common64
; R12 is callee-saved under the System V AMD64 ABI. Its original value
; is already in the interrupt frame. Preserve the frame pointer in R12
; while aligning the stack for the native C++ call.
isr_common64:
    cld
    PUSH_REGISTERS
    mov r12, rsp
    mov rdi, rsp
    and rsp, -16
    call isr_common_handler
    test eax, eax
    jnz process_return_kernel
    mov rsp, r12
    POP_REGISTERS
    add rsp, 16
    iretq

irq_common64:
    cld
    PUSH_REGISTERS
    mov r12, rsp
    mov rdi, rsp
    and rsp, -16
    call irq_common_handler
    test eax, eax
    jnz process_return_kernel
    mov rsp, r12
    POP_REGISTERS
    add rsp, 16
    iretq

section .text
global process_enter_user
global process_return_kernel

; void process_enter_user(const UserContext64* context)
; RDI contains the native context pointer under System V AMD64.
; Called with interrupts disabled, user CR3 active and TSS RSP0 configured.
process_enter_user:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    ; R12/R13 are already saved in the suspended caller frame.
    ; Preserve the user context pointer and exact return frame address
    ; across the C++ owner-local registration call.
    mov r12, rdi
    mov r13, rsp
    mov rdi, r13
    and rsp, -16
    call process_arm_return64
    test eax, eax
    jz invalid_process_return64
    mov rsp, r13
    mov rax, r12

    ; Construct the five-qword privilege-changing IRETQ frame.
    push qword 0x23
    push qword [rax + 128]
    mov rdx, [rax + 136]
    and edx, 0x00000CD5
    or edx, 0x202
    push rdx
    push qword 0x1B
    push qword [rax + 120]

    ; Long Mode uses flat addressing. Do not inherit kernel FS/GS selectors.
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
    mov r9,  [rax + 48]
    mov r8,  [rax + 56]
    mov rdi, [rax + 64]
    mov rsi, [rax + 72]
    mov rbp, [rax + 80]
    mov rbx, [rax + 88]
    mov rdx, [rax + 96]
    mov rcx, [rax + 104]
    mov rax, [rax + 112]
    iretq

; Abandon the user interrupt frame after the C++ handler saves its context.
; Restore the suspended kernel caller. The dispatcher restores kernel CR3
; and interrupt flags after this function returns.
process_return_kernel:
    cli
    cld
    ; R12 retains the normalized interrupt frame pointer across the
    ; original C++ ISR/IRQ call. Validate and consume the matching CPU
    ; return record before abandoning the current hardware trap stack.
    mov rdi, r12
    and rsp, -16
    call process_consume_return64
    test rax, rax
    jz invalid_process_return64
    mov r12, rax
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov rsp, r12
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; Fail closed on missing, stale or foreign return metadata.
; Never attempt to recover by switching to an unchecked stack pointer.
invalid_process_return64:
    cli
.halt:
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
