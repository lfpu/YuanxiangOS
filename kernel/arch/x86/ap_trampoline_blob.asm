BITS 64
section .rodata align=16

global ap_trampoline_blob_start
global ap_trampoline_blob_end
ap_trampoline_blob_start:
    incbin AP_TRAMPOLINE_BINARY
ap_trampoline_blob_end:

section .note.GNU-stack noalloc noexec nowrite progbits
