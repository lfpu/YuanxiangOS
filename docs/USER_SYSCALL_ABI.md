# YuanxiangOS V3 User Application and System Call ABI

Status: historical V3 i386 design and acceptance record. The current native AMD64 ABI is 0x00040000; the obsolete i386 ABI is not supported. See the current AMD64 ABI section at the end of this document and YUANXIANGOS_SDK.md for application development. Historical statements below do not describe current production support.

## 1. Execution boundary

V3 user applications execute at CPL3 in private virtual address spaces. They do not receive kernel function pointers, framebuffer addresses, supervisor object pointers or direct hardware access.

The existing V2 trusted module ABI remains separate. A user executable must never be passed to the trusted Ring 0 module query entry point.

## 2. User executable format

The initial production user application loader will support a restricted ELF32 little-endian i386 ET_EXEC profile with fixed user virtual addresses. Each process has its own address space, so identical executable virtual addresses do not conflict.

Requirements:

- Validate ELF identity, architecture, version, header sizes and program-header bounds.
- Validate every PT_LOAD segment before committing resources.
- Reject integer overflows, overlapping page ranges, supervisor addresses, stack overlaps and unsupported dynamic linking requirements.
- Require file size to be less than or equal to memory size.
- Zero-initialize allocated memory, including BSS and partially populated pages.
- Derive page write permissions from segment flags.
- Require the entry point to reside within a valid executable segment.
- Bound image size and physical page ownership.
- Roll back all allocated resources after any loading failure.
- Never execute executable entry points in supervisor mode.

Standard non-PAE paging cannot enforce NX. Executable segment validation is a loader policy, not hardware execute-disable enforcement.

## 3. System call transport

Architecture: i386 protected mode.

Transport: INT 0x80, DPL3 interrupt gate.

Proposed V3 ABI version: 0x00030000.

Register convention:

- EAX: system call number; return value or negative error code.
- EBX, ECX, EDX, ESI, EDI: up to five 32-bit arguments.
- Other general-purpose registers are preserved according to the syscall ABI.

## 4. Initial syscall allocation

| Number | Name | Purpose |
|---|---|---|
| 0 | Yield | Return to the dispatcher voluntarily |
| 1 | Exit | Terminate the current process with a status |
| 2 | GetAbiVersion | Query runtime ABI compatibility |
| 3 | GetPid | Retrieve the current process identifier |
| 4 | WriteLog | Copy a bounded user buffer to diagnostic output |
| 5 | GetTicks | Query the monotonic timer tick counter |
| 16 | ReceiveEvent | Receive a copied application event |
| 17 | SubmitDrawCommands | Submit bounded window-relative drawing commands |
| 18 | RequestRedraw | Request desktop repaint |
| 19 | SetWindowTitle | Set the title of an owned window |
| 20 | GetClientInfo | Query owned window client dimensions |

Numbers 16 through 20 are reserved until GUI IPC implementation is validated. Unimplemented calls return ENOSYS.

## 5. User pointer validation

- Validate the complete address span before copying.
- Reject null, overflow, supervisor addresses, absent pages and insufficient write permission.
- Apply strict maximum message and buffer sizes.
- Copy user input into kernel-owned memory before interpretation.
- Never retain user pointers inside kernel resource objects.
- Zero-length behavior must be explicitly defined for each syscall.
- Return errors for malformed requests rather than terminating the entire kernel.

## 6. GUI IPC

The window manager remains a supervisor service. Applications communicate through copied event messages and bounded rendering requests. Window handles are validated against process ownership. Rendering is clipped to the owned window client area.

Applications must not be allowed to submit arbitrary kernel pointers, callbacks, desktop coordinates or unrestricted framebuffer operations.

The initial Counter migration must preserve increment, decrement, reset, hover, mouse capture, minimize, restore, maximize, close, reopen and Launcher behavior.

## 7. Required acceptance tests

1. Load and execute a genuinely independent ELF32 user application from the YuanxiangOS filesystem.
2. Verify ABI negotiation, PID query and syscall return values.
3. Reject malformed ELF files without physical memory leakage.
4. Reject invalid, overflowing, unmapped and supervisor pointers.
5. Reject writes to read-only user buffers.
6. Reject access to another process's resources.
7. Verify bounded IPC queues and drawing command validation.
8. Verify process cleanup after normal exit, window closure and hardware fault.
9. Run the migrated Counter through the existing GUI regression with explicit evidence of CPL3 execution.
10. Preserve kernel binary independence when rebuilding only the user application.

## 8. Independent user executable validation

UserProbe.gapp is now independently compiled using the SDK syscall header and sdk/linker/user_i386.ld.

Verified ELF properties:

- ELF32, little-endian, Intel 80386, ET_EXEC.
- Entry point: 0x40000000.
- File size: 8704 bytes.
- RX segment at 0x40000000, file and memory size 0x45C.
- RW segment at 0x40001000, file size 4 bytes, memory size 0x2020.
- No undefined external symbols.

All five QEMU RAM configurations from 32 to 512 MiB passed independent file execution. Two processes loaded the same executable from /Applications/UserProbe.gapp, independently validated CPL3, syscall ABI version, PID, initialized data, zeroed BSS, yield/resume and invalid pointer handling. Both exited with status zero after two dispatches. Physical-memory statistics returned to their pre-test baseline.

System calls 0 through 5 are implemented and tested. GUI calls 16 through 20 remain pending. The legacy Counter.gapp is still executed as a trusted V2 module.

## 9. GUI IPC implementation contract

The new gui_ipc.h SDK header defines pointer-free wire structures shared between the user process and the kernel.

- Event: 56 bytes.
- ClientInfo: 24 bytes.
- DrawCommand: 92 bytes, including a fixed 64-byte text field.
- Event queue capacity: 64 entries per bound process.
- Maximum draw commands per frame: 64, totaling 5888 bytes.
- Maximum client dimension: 8192 pixels.

ReceiveEvent copies a single event into a validated writable user buffer. Empty queues return EAGAIN. A failed copy must not dequeue the event.

SubmitDrawCommands accepts a window handle, user command-buffer address, command count and generation. The complete buffer is copied and validated before any frame is committed. Failed submissions preserve the previous committed frame. Window handles must match the process-owned binding, and stale generations must be rejected.

Draw operations are declarative: fill rectangle, outline rectangle, rounded rectangle, text and line. Every field must be validated with overflow-safe bounds and bounded text termination. Recorded commands contain no executable callbacks or native pointers.

The existing kernel AppServices interface provides clipping and rendering when the desktop replays a committed frame. Syscalls record requests only; they do not run GUI callbacks or perform immediate framebuffer rendering.

Mouse input, focus, window size and visibility transitions are delivered through copied events. Queue overload must be handled explicitly, with pointer cancellation and resynchronization rather than silently leaving mouse capture state inconsistent.

Implementation status: protocol and kernel interface defined; queue implementation, syscall dispatch integration, drawing validation, ownership tests and Counter migration remain pending.

## 10. V3.3 Counter migration acceptance

CounterUser.gapp is now the desktop Counter application (AppId 4), using ABI 0x00030000. The legacy Counter.gapp is retained for trusted compatibility testing only and is not registered as the desktop Counter.

Verified in QEMU:

- All five RAM configurations from 32 to 512 MiB passed.
- Counter application logic executes at CPL3 in its own address space.
- Window information, input events, drawing commands and title changes use INT 0x80 IPC.
- User code receives no supervisor callback pointers or framebuffer addresses.
- Invalid window handles, supervisor pointers, overflowing pointers, read-only output buffers, invalid command types, excessive command counts and stale frame generations are rejected.
- The full Counter GUI interaction regression passed pixel assertions.
- Increment, decrement, reset, negative counts, hover/capture behavior, invalid clicks, minimize, restore, maximize, close, reopen and Launcher startup are preserved.
- Three independent launches passed the CPL3 IPC checks.
- Two completed window closures reclaimed the expected physical pages and removed the corresponding process records.

Reproducible tests: test_memory_qemu.py, test_counter_qemu.py and validate_counter_user.py.

The remaining V4 work is to generalize the Counter-specific registration bridge, provide a reusable SDK runtime, define a pointer-free application manifest, add independent application packaging and verify a second GUI application without kernel-side application-specific code.

Additional hardening is still required for general applications, including comprehensive CPU exception coverage and isolation of extended processor state. The current passing tests do not constitute a complete security audit.

## Current native AMD64 syscall ABI

The normative public declarations are in sdk/include/yuanxiangos/syscall.h. ABI version is 0x00040000. INT 0x80 uses RAX for the call number and signed result, with RBX, RCX, RDX, RSI and RDI supplying up to five full-width arguments. Pointer accessibility, scalar bounds, capability checks and resource ownership are enforced at the kernel boundary.

### Unified runtime syscall additions

| Number | Name | Contract |
|---|---|---|
| 71 | StandardRead | Read from a process-local standard descriptor |
| 72 | StandardWrite | Write to a process-local standard descriptor |
| 73 | StandardWait | Wait for descriptor readiness with a bounded timeout |
| 74 | StandardClose | Close a process-local descriptor |
| 75 | ApplicationSubmit | Copy and submit a bounded execution request |
| 76 | ApplicationInspect | Inspect a caller-owned execution relationship |
| 77 | ApplicationCancel | Request cancellation of a caller-owned relationship |
| 78 | ApplicationRelease | Request release and reclamation |
| 79 | ApplicationCommandAt | Enumerate capability-filtered command metadata |

Standard descriptors 0, 1 and 2 identify stdin, stdout and stderr. Transfers are nonblocking and limited to 512 bytes per call. Positive results represent actual transferred bytes. A positive-capacity read returning zero represents EOF. WouldBlock is -11, InvalidArgument is -22, BadAddress is -14 and InvalidDescriptor is -9. StandardWait accepts Readable, Writable and Hangup masks, with a maximum timeout of 30000 ticks.

Application management calls require a kernel-granted ApplicationLaunch or CliApplicationLaunch capability. LaunchRequest is 268 bytes, LaunchInfo is 32 bytes and CommandInfo is 176 bytes. Execution handles are owner-scoped, monotonically allocated positive identifiers, not PIDs. Ordinary child applications do not inherit shell launch authority. Foreign handles are rejected even when the caller independently possesses launch authority.

Execution requests are copied before returning; kernel resource mutations are performed in trusted main context. Cancellation and release are requests rather than synchronous destruction. Output redirection uses bounded session-owned transactions and rolls back on faults, cancellation or failed publication. Existing syscall numbers and ABI version remain unchanged.

See YUANXIANGOS_SDK.md and UNIFIED_APPLICATION_RUNTIME_MIGRATION.md for implementation and acceptance evidence. These bounded QEMU and host tests do not constitute comprehensive production security certification.
