# YuanxiangOS V3 User Mode Architecture

## 1. Objective

Introduce hardware-enforced isolation for independently compiled applications while preserving the working Pacific GUI and trusted V2 module runtime during migration.

## 2. Implementation sequence

### V3.1 CPU protection and virtual memory

- Extend the x86 GDT with kernel and user code/data descriptors.
- Implement a 32-bit TSS with a valid Ring 0 interrupt stack and disabled user I/O permissions.
- Preserve existing kernel segment selectors where possible.
- Implement non-PAE 32-bit paging using 4096-byte pages allocated by PMM.
- Establish supervisor-only kernel mappings, including kernel image, kernel stack, heap, boot modules and active framebuffer MMIO.
- Enable CR0.WP to enforce supervisor writes to read-only pages.
- Provide page mapping, unmapping, address translation and permission validation.
- Preserve identity mappings required by the existing physical allocator and V2 native loader.
- Do not mark the shared kernel identity mapping as user-accessible.

### V3.2 Process execution

- Create per-process page directories and private user memory mappings.
- Allocate independent user and kernel stacks.
- Load application code into user-accessible virtual addresses backed by private physical pages.
- Enter Ring 3 through a validated IRET frame.
- Save and restore execution context through interrupt and syscall frames.
- Introduce a scheduler with bounded execution and explicit process lifecycle states.
- Reclaim process-owned physical pages after termination.

### V3.3 System calls and application migration

- Define a new versioned syscall ABI independent of V2 kernel function pointers.
- Use a dedicated DPL3 software interrupt gate as the initial syscall entry mechanism.
- Validate all user pointers, buffer sizes, page permissions and resource ownership.
- Transfer application events and drawing requests through copied, bounded structures.
- Keep WindowManager and framebuffer access in supervisor mode.
- Terminate a faulting user process without terminating the kernel or other applications.
- Migrate Counter to Ring 3 without requiring direct VGA access or kernel pointers.

## 3. Important security boundaries

A V2 ELF module is trusted Ring 0 code even when independently compiled. It must not be advertised as sandboxed. The V3 user-mode executable must not use the V2 module query path that directly executes native code in Ring 0.

Standard non-PAE i386 paging has no NX bit. Read/write and user/supervisor permissions can be enforced, but hardware execute-disable protection requires additional CPU and paging capabilities. Do not claim NX enforcement in the initial V3 implementation.

## 4. Verification gates

1. Existing YuanxiangOS desktop boots after GDT/TSS changes.
2. Paging initialization succeeds without corrupting framebuffer or allocator memory.
3. Mapping, translation, permission validation and page-table reclamation tests pass.
4. A minimal user program successfully enters CPL3 and invokes a syscall.
5. Attempts to access supervisor memory or execute privileged instructions fault and terminate only the user process.
6. Multiple processes maintain separate stacks, address spaces and state.
7. Counter operates through the new user ABI.
8. Existing GUI lifecycle tests, allocator tests and multi-resolution regression pass.

Status: V3 design started. CPU protection, virtual memory, process execution and system calls are not yet implemented or verified.

## 5. Initial virtual address layout

The first VMM implementation uses ordinary 32-bit, non-PAE, two-level paging with 4096-byte pages.

| Virtual range | Purpose | Privilege |
|---|---|---|
| 0x00000000-0x3FFFFFFF | Kernel identity mapping, physical RAM and existing native modules | Supervisor |
| 0x40000000-0xBFFFFFFF | Private application mappings | User, controlled per page |
| 0xC0000000-0xFFFFFFFF | High physical/MMIO identity mappings, including framebuffer | Supervisor |

The initial physical RAM ceiling is 1 GiB. Initialization must explicitly reject unsupported configurations rather than silently overlap physical identity mappings with the private user address window. A later higher-half kernel or dedicated physical mapping window can remove this restriction.

Page zero will remain unmapped to detect null-pointer accesses. Kernel text and read-only data will be protected using page permissions and CR0.WP. Framebuffer mappings will remain supervisor-only and use appropriate cache-disable settings initially.

Each process owns a private page directory and private user page tables. Kernel mappings are shared without user permission. A process cannot modify or remove shared kernel mappings through the VMM API.

Page-table ownership and application data-frame ownership are deliberately separate. VMM manages paging structures; the future process manager owns application image, stack and heap frames. This prevents accidental double-free during process termination.

Before paging is enabled, exception handling must report page faults and halt safely instead of repeatedly returning to a faulting instruction. Once process management exists, user faults will terminate the affected process and return to the scheduler.

## 6. V3.1 implementation and validation results

GDT, TSS and virtual memory initialization are implemented and verified in QEMU with 32, 64, 128, 256 and 512 MiB of RAM.

- GDT: six descriptors, including Ring 0 and Ring 3 code/data segments and the TSS descriptor.
- TSS: 104-byte x86 TSS, valid ESP0/SS0, I/O bitmap disabled.
- Paging: 4096-byte pages, non-PAE, CR0.PG and CR0.WP enabled.
- Permanent paging overhead: 513 physical pages, 2101248 bytes (2052 KiB).
- Observed kernel page directory: 10948608.
- Kernel text and read-only data mapped supervisor-only and read-only.
- Null page unmapped.
- Private user address spaces: independent directories and page tables.
- Real CR3 switching and distinct physical mappings at identical virtual addresses verified.
- User pointer validation, cross-page boundaries, write permissions and overflow rejection verified.
- Temporary page directories, page tables and data frames reclaimed without allocator leakage in the self-test.
- Existing PMM, HEAP, ELF and MODULE tests continue to pass.
- Existing external Counter.gapp dynamically registers successfully after paging is enabled.

The production ISO was regenerated and its extracted kernel SHA256 matched the new kernel binary. The previous failed build was a source-generation syntax error, not a paging runtime failure.

Remaining validation: GUI interaction under paging, actual CPL3 execution, hardware-generated user protection faults and process scheduling. Counter remains a trusted Ring 0 module at this stage.

## 7. V3.2 process execution design

The first process manager will use a bounded round-robin dispatcher integrated with the existing desktop kernel main loop. Kernel GUI execution remains in Ring 0, while user processes execute with CS=0x1B and SS=0x23.

Each process owns a page directory, user image pages, a 16 KiB user stack and a 16 KiB supervisor interrupt stack. User stack guard pages remain unmapped. Process states include Ready, Running, Blocked, Exited and Faulted.

The dispatcher saves its kernel continuation before entering Ring 3 through IRET. User interrupts use TSS.ESP0 to enter the supervisor stack. The interrupt path can either resume the interrupted user context or return to the saved kernel dispatcher continuation. CR3 returns to the kernel directory before process resources are reclaimed.

PIT IRQ0 will provide bounded execution quanta. User code cannot monopolize the GUI by entering an infinite loop. Interrupt handlers must acknowledge the PIC before returning control to the dispatcher.

The first DPL3 control interrupt will support minimal yield and exit operations for processor execution testing. The production syscall interface and GUI IPC protocol will follow in V3.3.

### V3.2 acceptance tests

1. Execute actual user instructions through IRET with CPL=3 verified from the interrupt frame.
2. Yield to the kernel and resume the same user instruction stream with registers and stack preserved.
3. Run two processes with identical virtual addresses backed by different physical pages.
4. Preempt a non-yielding user loop using a hardware timer interrupt.
5. Reject Ring 3 access to kernel memory through a hardware page fault.
6. Reject Ring 3 CLI and port I/O through a general-protection fault.
7. Reject writes to read-only user image pages.
8. Return safely to the kernel after exit or fault.
9. Reclaim process-owned data frames, stacks and paging structures without leaking physical pages.
10. Preserve the existing Pacific desktop and V2 Counter application during the transition.

## 8. V3.2 acceptance results

All five QEMU RAM configurations (32, 64, 128, 256 and 512 MiB) passed the process execution acceptance tests.

Verified capabilities:

- Real Ring 3 execution using IRET, user CS=0x1B and SS=0x23.
- INT 0x80 control interrupt, voluntary yield and normal process exit.
- User register and stack preservation across dispatches.
- Independent process address spaces with identical virtual addresses and different physical backing pages.
- Round-robin scheduling of multiple processes.
- Hardware PIT preemption of an infinite user loop: 100 Hz timer, five ticks per quantum, approximately 50 ms.
- Supervisor memory access denied by hardware page protection.
- Writes to read-only user code denied by hardware page protection.
- CLI and port I/O denied through general-protection exceptions.
- Unmapped user stack guard page protection.
- Safe return to the supervisor dispatcher after user exit or fault.
- Complete reclamation of process-owned frames, kernel stacks and private paging structures in the acceptance tests.
- Desktop main-loop integration with bounded user execution.

The initial round-robin test failed because its expected first process did not match the scheduler cursor left by an earlier test. Explicit initialization of the test cursor resolved this without changing the production scheduling policy or removing assertions.

The existing external Counter.gapp also passed the complete QEMU GUI interaction and lifecycle regression after paging and scheduling were enabled. Counter is still a trusted V2 Ring 0 module; migration to the user syscall ABI is the next phase.

Current limitations: single-core execution, integer register context only, no production user ELF loader, no general-purpose IPC, and no complete syscall ABI. These limitations must be addressed or explicitly documented before treating the user runtime as a general application platform.

## V4 completion

The production GUI application host is now manifest-driven. CounterUser.gapp and ColorDemo.gapp are independently built static ELF32 executables. Both execute at CPL3 in separate address spaces and communicate with the kernel through validated GUI IPC syscalls.

The complete application lifecycle is: independent compilation, ISO packaging, GRUB module loading, read-only filesystem publication, ELF and manifest validation, application registration, dynamic Dock/Launcher enumeration, process creation, scheduled execution, GUI IPC, termination and resource reclamation.

CPU exception entry stubs cover vectors 0–31. The integer-only user ABI restricts ordinary x87/MMX/SIMD state access using CR0.TS rather than implementing floating-point context switching. Illegal-instruction and x87 fault tests demonstrate that the offending process can be terminated and reclaimed while subsequent healthy processes continue running.

All five RAM configurations passed. Counter and Colors concurrent execution, independent application state, window lifecycle, syscall permissions and physical memory reclamation passed automated QEMU testing. The SDK GUI lifecycle also passed at 1920x1080, 1280x720, 1024x768 and 640x480.

Refer to YUANXIANGOS_SDK.md for the public development workflow, acceptance results and remaining architectural limitations.
