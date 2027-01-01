# YuanxiangOS V2.2 Memory Architecture

## 1. Scope

Implement a physical page allocator and a kernel heap for trusted Ring 0 applications before introducing ELF32 application loading. This phase does not provide virtual address isolation or safe execution of untrusted applications.

## 2. Physical Memory Manager

- Consume the Multiboot 1 memory map when boot magic and map metadata are valid.
- Use 4096-byte physical pages and static allocation metadata.
- Initially classify all pages as unavailable. Release only complete pages in validated type-1 available RAM ranges, then reserve all overlapping non-available ranges.
- Limit managed physical addresses to a supported range below 4 GiB, using 64-bit arithmetic for memory map bounds and overflow checks.
- Reserve low memory below 1 MiB, the entire loaded kernel including BSS, stack and graphics backbuffer, Multiboot metadata, module descriptors and payloads, framebuffer/MMIO ranges and relevant bootloader structures.
- Use distinct reserved, available and allocated states to prevent freeing reserved memory and detecting double-free errors.
- Support aligned contiguous page allocation, release and statistics.
- Reject malformed memory maps and invalid allocation requests without returning unsafe addresses.
- No unsafe fallback allocation when the Multiboot memory map is missing.

## 3. Kernel Heap

- Allocate heap backing storage through PMM.
- Provide explicit allocation and release APIs with at least 16-byte alignment.
- Check size arithmetic and initialization state.
- Track allocated blocks and coalesce adjacent free blocks.
- Detect invalid pointers and double frees.
- Do not introduce global new/delete dependencies until the runtime contract is defined.
- Initial allocator usage is restricted to the kernel main context, not IRQ handlers.

## 4. Boot Integration

Initialize memory management before independent application loading and before interrupts are enabled. Preserve existing graphics initialization and the Pacific desktop. A failed allocator initialization must disable dependent features rather than allocate from unverified physical memory.

## 5. Verification gates

- ELF section and load-segment boundary verification.
- Reserved kernel, framebuffer and boot module exclusion.
- Page alignment, allocation uniqueness and contiguous allocation.
- Exhaustion, invalid free and double-free rejection.
- Heap alignment, splitting, reuse, coalescing and exhaustion.
- Serial diagnostics reporting actual available, reserved and allocated memory.
- QEMU boot tests with multiple RAM sizes, followed by Counter regression testing.

Implementation and runtime verification are pending at document creation.

## 6. Implementation and QEMU verification

Implemented modules:

- kernel/memory/physical_memory.h/.cpp
- kernel/memory/kernel_heap.h/.cpp
- kernel/memory/memory_init.h/.cpp

The PMM uses a two-bit page-state map with 256 KiB of static metadata, supports 4096-byte pages, aligned contiguous allocation and exact allocation-run release. KernelHeap uses a 1 MiB backing allocation, 16-byte alignment, block splitting and adjacent free-block coalescing.

Verified ELF32 kernel reservation boundaries:

- Kernel start: 0x00100000
- BSS start: 0x0011A000
- BSS end: 0x0095D80D
- Kernel end: 0x0095E000

Compilation, linking, Multiboot validation, unresolved-symbol checks and GRUB ISO verification passed.

### QEMU results

| Configured RAM | Managed pages | Reserved pages | Free pages before heap | Free pages after heap | Result |
| --- | ---: | ---: | ---: | ---: | --- |
| 32 MiB | 8160 | 2403 | 5757 | 5501 | PASS |
| 64 MiB | 16352 | 2403 | 13949 | 13693 | PASS |
| 128 MiB | 32736 | 2403 | 30333 | 30077 | PASS |
| 256 MiB | 65504 | 2403 | 63101 | 62845 | PASS |
| 512 MiB | 131040 | 2403 | 128637 | 128381 | PASS |

All five configurations reported PMM SELF TEST PASS, HEAP SELF TEST PASS and MEM READY. Heap capacity was 1048576 bytes, free payload was 1048544 bytes, allocated blocks were zero and free blocks were one after self-tests. All temporary PMM test allocations were released. The heap retained exactly 256 physical pages.

Framebuffer remained 1920x1080x32 at physical address 0xFD000000, with pitch 7680 bytes.

Test script: test_memory_qemu.py.
Logs: build/memory-test/.

Remaining coverage: malformed boot metadata, overlapping synthetic memory-map cases, full physical-page exhaustion, boot-module reservations with actual modules, physical hardware, and desktop regression after allocator integration. User-mode isolation remains a later milestone.

### Desktop regression result

After PMM and KernelHeap integration, the QEMU Counter regression script completed successfully in 136.8 seconds. Screenshot assertions passed for count changes, reset, invalid clicks, state preservation, close/reopen and independent Launcher startup.

V2.2 implementation and baseline runtime acceptance are complete. Remaining allocator stress and malformed boot metadata coverage is retained for final validation.
