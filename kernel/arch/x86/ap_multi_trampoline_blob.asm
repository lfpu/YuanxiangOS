BITS 64
section .rodata align=16

global ap_multi_trampoline_blob_start
global ap_multi_trampoline_blob_end
ap_multi_trampoline_blob_start:
    incbin AP_SLOT_70000
    incbin AP_SLOT_71000
    incbin AP_SLOT_72000
    incbin AP_SLOT_73000
    incbin AP_SLOT_74000
    incbin AP_SLOT_75000
    incbin AP_SLOT_76000
ap_multi_trampoline_blob_end:

%if ap_multi_trampoline_blob_end - ap_multi_trampoline_blob_start != 7 * 0xE00
    %error Invalid multi-AP trampoline blob size
%endif

section .note.GNU-stack noalloc noexec nowrite progbits
