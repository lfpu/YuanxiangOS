; Cooperative AMD64 integer and legacy floating-point context switch.
; Caller validates both images, CPU capabilities, IRQ exclusion and
; exclusive ownership. Extended XSAVE state is deliberately unsupported.
BITS 64
DEFAULT REL
section .text

extern scheduler_context_switch64

; void scheduler_fpu_switch64(uintptr_t* outgoing_rsp,
;     uintptr_t incoming_rsp, void* outgoing_fpu, const void* incoming_fpu);
; SysV: RDI=outgoing_rsp, RSI=incoming_rsp, RDX=outgoing_fpu,
; RCX=incoming_fpu. Both FPU images are 512 bytes and 16-byte aligned.
global scheduler_fpu_switch64
scheduler_fpu_switch64:
    fxsave64 [rdx]
    fxrstor64 [rcx]
    jmp scheduler_context_switch64

section .note.GNU-stack noalloc noexec nowrite progbits
