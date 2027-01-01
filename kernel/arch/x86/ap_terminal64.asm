; Isolated AP exception terminal and private descriptor activation.
; Never call BSP ISR handlers or return from an AP exception.
BITS 64
section .text

global ap_terminal_exception64
ap_terminal_exception64:
    cli
    ; Preserve the published resources and stop this CPU. The BSP's bounded
    ; handshake timeout will quarantine the startup page and private stack.
    ; Do not touch shared logging, allocation, scheduler or interrupt state.
.halt:
    hlt
    jmp .halt

; SysV AMD64:
; RDI = validated private GDTR pointer
; RSI = validated AP terminal IDTR pointer
; Both descriptor images must remain owned for this boot.
global ap_activate_private_descriptors64
ap_activate_private_descriptors64:
    cli
    ; The temporary IDT references selector 0x18. Once the permanent
    ; GDT is installed this selector is no longer a kernel code segment.
    ; Keep this transition minimal; the private IST IDT is installed
    ; immediately after the new TSS is active.
    lgdt [rdi]
    ; Refresh CS because the trampoline uses selector 0x18 for long mode,
    ; while the permanent YuanxiangOS GDT uses selector 0x08.
    push qword 0x08
    lea rax, [rel .reload_cs]
    push rax
    retfq
.reload_cs:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov ax, 0x28
    ltr ax
    lidt [rsi]
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
