# YuanxiangOS x86-64 Migration

## 1. Objectives

- Native 64-bit x86 kernel and native ELF64 applications.
- Preserve Pacific GUI, application lifecycle, process isolation, GUI IPC, VirtIO GPU and VBoxVGA performance features.
- Preserve `build.bat grubiso` as the canonical build entry point.
- Produce one bootable ISO supporting Legacy BIOS and UEFI, subject to actual firmware and GRUB validation.
- Support LattePanda Cherry Trail hardware without overwriting the installed Ubuntu during initial testing.

## 2. Architecture decisions

- Compiler: GCC x86-64, freestanding LP64, System V AMD64 calling convention, no red zone, no implicit SIMD/FPU use during initial migration.
- Boot: GRUB enters a protected-mode bootstrap, which establishes PAE paging, EFER.LME and a 64-bit code segment before invoking native C++.
- Prefer Multiboot 2 for the final common BIOS/EFI handoff. Normalize boot memory maps, framebuffer information and modules behind an internal BootInfo contract instead of exposing protocol-specific encodings throughout the kernel.
- Paging: four-level PML4/PDPT/PD/PT, 512 64-bit entries per table, 4 KiB pages. Temporary bootstrap may use 2 MiB pages.
- Physical memory: initially support allocatable RAM below 4 GiB, using 64-bit arithmetic for all range validation. Do not expose reserved firmware or MMIO regions as allocatable memory.
- Keep supervisor-only identity mappings for the supported physical memory and MMIO ranges. Move the private user virtual window to a separate canonical lower-half PML4 slot, starting at 0x0000008000000000. Use an explicitly compatible compiler code model and linker layout for native applications.
- Preserve unmapped null page, stack guards, read-only kernel text and rodata, user/supervisor isolation and process-owned frame accounting.
- Interrupts: 16-byte IDT gates, 10-byte descriptor pointers, 64-bit TSS with RSP0 and dedicated IST stack for double fault, full general-purpose register context, ABI-aligned handler stack and IRETQ.
- System calls: retain INT 0x80 transport initially with a documented 64-bit register ABI; use full-width pointer arguments, signed return values, explicit length and handle validation. Native SYSCALL/SYSRET optimization is deferred.
- Applications: ELF64 EM_X86_64, static ET_EXEC for user applications, ET_DYN with explicitly validated RELA relocations for trusted modules. Introduce new architecture-specific ABI versions and reject incompatible ELF32 binaries safely.
- Preserve fixed-width pointer-free IPC and manifest fields; update native callback pointers and layout assertions.
- Graphics: retain existing CPU compositor and backend selection; widen framebuffer and MMIO addresses; retain validated DMA limits and cache policies.
- Hardware: firmware framebuffer first, PCI enumeration, bounded PS/2 probing and explicit diagnostics. USB xHCI/HID and eMMC hardware support must not be reported as working until implemented and tested.

## 3. Migration stages

1. Isolated ELF64 bootstrap and serial smoke test.
2. Native kernel integration and permanent four-level paging.
3. Interrupts, Ring 3, process switching and syscall migration.
4. ELF64 application loader, SDK and application rebuild.
5. Graphics and input subsystem migration.
6. BIOS/EFI hybrid ISO and regression tests.
7. LattePanda USB boot and hardware acceptance.

## 4. Acceptance gates

- `readelf` confirms ELF64 and AMD x86-64 machine type for kernel and native applications.
- Bootstrap validates active Long Mode and 64-bit pointer size at runtime.
- Kernel memory tests pass, including 4 GiB guest configuration, address-space isolation and resource reclamation.
- User-mode tests cover yield, exit, preemption, invalid pointers, privileged instructions and page faults.
- Existing Pacific applications and GUI IPC remain functional.
- VirtualBox BIOS and EFI, QEMU BIOS and OVMF EFI are tested independently.
- Inspect ISO El Torito entries and hybrid boot metadata; verify EFI removable-media paths and application contents.
- Distinguish virtual-machine validation, ISO structural validation and actual LattePanda/Rufus hardware testing.

## 5. Initial environment

WSL x86_64, GCC 15.2.0, NASM 3.01, binutils 2.46, GRUB 2.14, xorriso 1.5.6. Only i386-pc GRUB platform currently installed. EFI platform modules, QEMU x86-64 and OVMF are not currently available in the inspected WSL environment.

Status: architecture reviewed; implementation and runtime validation pending.

## 6. Bootstrap implementation notes

NASM 3.01 emits relocation warnings for 32-bit absolute and relative section-crossing references in ELF64 objects. These references are intentional in the protected-mode bootstrap and RIP-relative native code. Suppress only `reloc-abs-dword` and `reloc-rel-dword` for the bootstrap assembly target; retain other warnings as errors. The linker must still validate relocation ranges, and the bootstrap image must remain below 4 GiB.

The isolated bootstrap probe is built under `build/x86_64-probe/` and does not replace the stable production ISO. Static ELF validation is not evidence of successful Long Mode execution.

### Bootstrap static validation

- ELF64 executable, machine AMD x86-64, entry point 0x101000.
- Multiboot2 header validation passed.
- No undefined symbols.
- Bootstrap relocations successfully resolved within the low physical address range.
- BIOS El Torito boot entry and hybrid MBR generated successfully.
- Runtime Long Mode execution remains unverified.
- WSL dependency installation stopped because sudo requires interactive authentication. No packages were installed by that command.
- EFI ISO generation remains pending until GRUB EFI platform modules are available.

### BIOS runtime validation

Windows QEMU 11.0.50, qemu64 CPU, TCG, 128 MiB RAM, one CPU, Legacy BIOS:

- `[X64] Native C++ entry reached`
- `[X64] PASS: Long Mode, PAE, paging, LP64 and Multiboot2 handoff`

The guest reached native 64-bit C++ and passed its runtime CPU-state assertions. The first PowerShell harness did not expose the process exit code, resulting in a harness failure despite the successful guest serial assertion. This validates the isolated bootstrap, not the complete YuanxiangOS desktop kernel.

The corrected Windows QEMU harness returned exit code 33 and the expected guest PASS marker. The isolated BIOS bootstrap runtime gate is now confirmed. Windows QEMU also provides both IA32 and x86-64 EDK2 firmware images; WSL GRUB EFI modules remain missing.

## 7. Production boot integration

Introduce a bounded Multiboot2 normalization layer before enabling the production x86-64 kernel. Preserve existing framebuffer, physical memory and boot-module consumers through a normalized compatibility view during migration. This view is not the original Multiboot1 wire structure supplied by GRUB. All referenced memory must remain reserved until its consumers finish. The normalized boot information must be validated before graphics or memory initialization.

## 9. Native x86-64 memory management acceptance

Implemented permanent PML4/PDPT/PD/PT paging with 512 entries per table, 64-bit page entries and 4 KiB pages. The low 4 GiB supervisor identity window is separated from the private user PML4 slot at 0x0000008000000000. The user window spans 2 GiB.

QEMU BIOS runtime results:

| Guest RAM | PMM64 | HEAP64 | VMM64 | Exit code |
|---|---|---|---|---|
| 32 MiB | PASS | PASS | PASS | 33 |
| 128 MiB | PASS | PASS | PASS | 33 |
| 1024 MiB | PASS | PASS | PASS | 33 |
| 4096 MiB | PASS | PASS | PASS | 33 |

Validated physical allocation, alignment, release, heap allocation and coalescing, permanent CR3 activation, separate address spaces, high virtual addresses, read-only mappings, null-page exclusion, invalid-range rejection and page-table reclamation.

The original 1 GiB VMM restriction is removed in the native architecture probe. Physical allocation is still limited to firmware-described available RAM below 4 GiB. Passing with a 4096 MiB guest does not establish that remapped RAM above 4 GiB is usable. NX enforcement, higher physical address support and application-specific executable permissions remain separate work.

Logs: build/x86_64-probe/memory-32M.log, memory-128M.log, memory-1024M.log and memory-4096M.log.

## 10. Native interrupt and syscall migration

Implemented 16-byte IDT gates, 176-byte interrupt frames, 144-byte user contexts, full general-purpose register preservation, IRETQ and native AMD64 kernel continuation restoration.

The x86-64 process manager, IDT, interrupt assembly and GUI IPC implementation have passed individual compilation checks. Runtime Ring 3 validation is still pending.

Native UserABI version: 0x00040000. Legacy i386 version remains 0x00030000. INT 0x80 uses RAX for the call number and RBX, RCX, RDX, RSI, RDI for arguments. Pointer arguments retain their full native width. Signed error results are extended to 64 bits by the kernel.

GUI IPC wire layouts remain unchanged: Event 56 bytes, ClientInfo 24 bytes, DrawCommand 92 bytes. Window ownership checks and draw-command counts are validated before narrowing register values.

### Integrated native execution probe

The x86-64 probe now explicitly invokes IDT initialization and the UserMemory, UserElfLoader, GuiIPC and Process::Manager self-tests. All referenced components compiled and linked successfully using GCC with -m64, -mno-red-zone, -mgeneral-regs-only and -Werror. GRUB Multiboot2 validation also passed.

This establishes integrated build compatibility only. Native interrupt delivery, IRETQ, Ring 3 transitions, syscall dispatch, timer preemption, process reclamation and ELF64 execution still require runtime verification in QEMU.

### Native Ring 3 integration test: PASS

QEMU x86-64, BIOS boot, qemu64 CPU, 128 MiB RAM, Multiboot2 ISO.

- ELF64 executable, AMD x86-64 machine, entry address 0x101000.
- No unresolved symbols according to nm -u.
- IDT64 initialization completed.
- UserMemory bounded access self-test passed.
- ELF64 executable validation and malformed image rejection passed.
- GUI IPC self-test passed.
- Native Ring 3 process manager self-test passed.
- Previous boot, GDT64, TSS, PMM, heap and four-level paging tests passed in the same execution.
- QEMU debug-exit status: 33 (success).
- Serial log: build/x86_64-probe/ring3-128m.log.

The native execution probe is now operational. Production desktop integration, independently compiled ELF64 applications, trusted dynamic modules, graphical interaction, UEFI and physical hardware remain to be validated.

### Native x86-64 SDK and applications

- Added sdk/linker/user_x86_64.ld with application virtual base 0x0000008000000000 (512 GiB).
- Shared SDK build rules support ARCH=i386 and ARCH=x86_64.
- Native builds use -m64 -mcmodel=large -mno-red-zone -mgeneral-regs-only and elf_x86_64 linking.
- Native application artifacts are isolated under build/applications/x86_64/.
- UserProbe.gapp, CounterUser.gapp and ColorDemo.gapp compiled and linked successfully.
- Counter's shared UI code is separated from its trusted module export when compiled as a Ring 3 application.
- Native C/C++ application entry uses RSP modulo 16 equal to 8, matching the System V AMD64 function-entry convention.
- User manifest remains a pointer-free 136-byte structure; user ABI version distinguishes architecture-specific executables.
- Independent ELF64 application execution test is integrated into the bootstrap probe. Runtime acceptance is pending.
- Trusted dynamic module loading and production graphical application execution remain pending.

### Independent ELF64 application execution: PASS

QEMU BIOS, qemu64 CPU, 128 MiB RAM, exit status 33.

The independently compiled UserProbe.gapp executed successfully at virtual address 0x8000000000 in CPL3. ABI negotiation, PID, initialized data, zero-initialized BSS, yield/resume, high-address pointer transport, invalid address rejection, oversized syscall arguments and process memory reclamation passed.

CounterUser and ColorDemo were inspected as native ELF64 ET_EXEC binaries with RX and RW load segments, 136-byte manifests, native ABI version 0x00040000 and no unresolved symbols. Legacy i386 CounterUser compilation also passed. Graphical runtime acceptance remains pending.

### Native ELF64 dynamic modules and manifests: PASS

QEMU BIOS, qemu64 CPU, 128 MiB RAM, debug-exit status 33.

- Trusted module ABI: 0x00050000 for x86-64; legacy i386 remains 0x00020000.
- AMD64 callback table: 64 bytes; ModuleInfo: 216 bytes.
- Native callback addresses use uintptr_t without 32-bit truncation.
- Restricted ELF64 ET_DYN loader supports R_X86_64_RELATIVE with explicit signed RELA addends and 8-byte relocation writes.
- Real relocation fixture contains one 24-byte RELA record: target 0x4008, addend 0x4000. Relocated pointer execution and unload passed.
- Independently compiled Counter trusted module entry, native ABI negotiation, callback executable-range validation and physical page reclamation passed.
- ELF64 UserManifest metadata parsing, version validation and rejection of trusted modules passed.
- All previous native execution probe tests remain passing.

The trusted module loader retains its 4 MiB relative-image limit and does not support external symbol resolution or general-purpose dynamic linking. Full desktop registration and graphical interaction are not yet validated.

## Production AMD64 kernel integration

- Added Makefile.x86_64 with an isolated build/x86_64 output directory.
- Added the production Multiboot2 Long Mode bootstrap, linker64.ld and kernel_entry64.cpp.
- Native boot information is normalized into the existing kernel boot view before invoking the desktop kernel.
- Added architecture-specific interrupt flag preservation for GUI input snapshots and PCI configuration transactions.
- Migrated the production ELF loader self-test to ELF64 and explicit RELA addends, including malformed 64-bit offset and overflow rejection.
- All production C++ and NASM translation units compiled successfully with the native AMD64 toolchain, including Pacific GUI, PCI, VirtIO GPU and VBE page flipping.

This milestone establishes full production source compilation compatibility. Final linking, complete desktop startup, GPU DMA behavior, application interaction and firmware compatibility still require validation.

### First production AMD64 ISO build: PASS

The complete YuanxiangOS Pacific production kernel compiled and linked successfully. GRUB Multiboot2 validation passed.

- Production kernel: build/x86_64/kernel.bin.
- Production ISO: build/x86_64/yuanxiangos.iso.
- Four native applications packaged: Counter.gapp, UserProbe.gapp, CounterUser.gapp and ColorDemo.gapp.
- The package builder validates the ELF class and machine architecture of the kernel and applications, selects Multiboot1 or Multiboot2 commands according to the target, and verifies the packaged files byte-for-byte.
- Fixed the obsolete user-address-window restriction in VirtIO PCI and VBoxVGA MMIO checks.
- Native VirtIO DMA memory barriers now use MFENCE instead of 32-bit ESP addressing.
- Existing i386 build outputs remain separate.

The first production desktop runtime test is the next acceptance gate. The ISO was generated using the available GRUB i386-pc platform; EFI boot compatibility is not yet established.

### Production AMD64 desktop BIOS startup: PASS

QEMU pc machine, qemu64 CPU, 256 MiB RAM, standard VGA, 1920x1080x32 framebuffer at 0xFD000000.

- Native production kernel reached Long Mode and normalized Multiboot2 information.
- Framebuffer initialization and all memory, ELF, GDT, TSS, VMM, Ring 3, GUI IPC and scheduler self-tests passed.
- Two independently loaded UserProbe processes both exited with status 0 and no faults.
- Trusted module registration self-test passed.
- CounterUser and ColorDemo registered successfully with ABI 0x00040000; discovered=2, registered=2, rejected=0.
- Software graphics backend, wallpaper caching and interactive scheduling initialized.
- GUI performance logging confirmed initial desktop rendering.
- Production executable verified as ELF64 AMD64 with entry 0x101000 and no unresolved symbols.

Serial evidence: build/x86_64/desktop-bios-256m.log.

The VM remained active for the 20-second observation window. Visual desktop inspection and mouse-driven application interaction remain pending. ISO inspection confirms a BIOS El Torito boot entry and hybrid MBR, but no EFI boot entry yet.

### Native VirtIO GPU production startup: PASS

QEMU BIOS, 256 MiB RAM, qemu64 CPU, virtio-vga with legacy transport disabled.

- PCI device 1AF4:1050 detected.
- Firmware framebuffer: 1920x1080x32 at 0xFE000000.
- VirtIO GPU 2D initialization and scanout activation passed.
- Active graphics backend confirmed as virtio-gpu-2d.
- Initial desktop rendering, wallpaper cache and interactive scheduling initialized.
- All memory, process, module and application registration self-tests remained passing.
- Serial evidence: build/x86_64/desktop-virtio-256m.log.

Mouse-driven interaction and sustained graphical workload tests remain pending.

### UEFI build prerequisites

The WSL environment currently provides GRUB i386-pc only. Available but not installed: grub-efi-amd64-bin, grub-efi-ia32-bin and mtools. QEMU provides both IA32 and x86-64 EDK2 firmware images. A project-local GRUB toolchain is preferred where possible to avoid modifying the WSL bootloader configuration or requiring root privileges.

### Hybrid BIOS / UEFI ISO structure: PASS

Project-local GRUB EFI modules and mtools were downloaded and extracted without root privileges or changes to the WSL bootloader.

- BOOTX64.EFI: PE32+ AMD64, 6864896 bytes.
- BOOTIA32.EFI: PE32 i386, 5632000 bytes.
- Shared FAT EFI system partition: 32 MiB.
- Hybrid image: build/x86_64/yuanxiangos-hybrid.iso.
- ISO structure verified: BIOS and UEFI El Torito entries, GRUB2 MBR and GPT EFI system partition.
- EFI partition starts at sector 10776 and occupies 65536 sectors in the first generated image.
- All four native applications, the kernel and GRUB configuration passed byte-for-byte ISO extraction verification.
- Build command: make -f Makefile.x86_64 hybrid-iso.

Both EFI executable formats are verified structurally. BIOS, UEFI x64 and UEFI IA32 runtime acceptance is pending. The current ISO filesystem does not yet expose a separate /EFI/BOOT directory; this must be addressed for file-extraction-based USB creation tools such as Rufus ISO mode. Raw disk-image boot compatibility must also be tested separately.

### Initial hybrid firmware runtime results

- BIOS: full production desktop startup PASS using the hybrid ISO.
- UEFI x64: GRUB and native AMD64 kernel entry PASS; firmware identified correctly, but no supported framebuffer was provided. Desktop startup remains incomplete.
- UEFI IA32: GRUB successfully entered the same native AMD64 kernel; firmware identified correctly. Framebuffer handoff remains incomplete.
- Both EFI tests reported missing echo.mod and sleep.mod after changing the GRUB prefix to the ISO filesystem.
- The kernel intentionally stopped rather than attempting legacy VGA programming on EFI hardware.

Next acceptance gate: provide complete EFI GRUB module trees, ensure GOP graphics initialization, expose both removable-media EFI executables in the ISO filesystem, and repeat firmware runtime tests.

### UEFI x64 and IA32 production desktop startup: PASS

The revised hybrid ISO includes both EFI executables and complete GRUB EFI module trees. QEMU tests with 512 MiB RAM and EDK2 x64/IA32 firmware both completed production desktop initialization.

- Both firmware architectures entered the same native AMD64 kernel.
- Firmware bitness was correctly identified.
- GOP framebuffer: 1920x1080x32 at physical address 0x80000000.
- All memory, ELF, GDT, TSS, VMM, Ring 3, scheduler and GUI IPC self-tests passed.
- Both UserProbe processes exited successfully with status zero.
- CounterUser and ColorDemo registered successfully; rejected=0.
- Software rendering, wallpaper caching and interactive scheduling initialized.
- Previous EFI module-not-found errors no longer appeared.
- Serial logs: desktop-uefi-x86_64-v2.log and desktop-uefi-i386-v2.log under build/x86_64/.

The revised ISO retains BIOS and EFI El Torito entries, GPT and a 32 MiB EFI system partition. Both BOOTX64.EFI and BOOTIA32.EFI are also exposed in the ISO filesystem for file-extraction-based USB creation.

Physical USB boot, VirtualBox regression and graphical application interaction remain separate acceptance gates.

### Hybrid ISO USB mass-storage boot: PASS

QEMU q35 with an emulated xHCI controller and read-only USB mass-storage device successfully booted the hybrid ISO using both x64 and IA32 UEFI firmware. Both reached the native 64-bit production desktop, accepted the 1920x1080x32 GOP framebuffer, passed kernel and user-mode self-tests, and initialized interactive scheduling.

This validates the raw hybrid-image layout used by Rufus DD mode in the virtual environment. It does not establish physical LattePanda compatibility or native USB storage/HID driver support after firmware handoff.

Serial logs: build/x86_64/usb-uefi-x86_64.log and build/x86_64/usb-uefi-i386.log.

### VirtualBox 7.2.8 production boot regression: PASS

Independent YuanxiangOS64-Validation VM: 512 MiB RAM, 128 MiB VRAM, one CPU, Long Mode enabled, VBoxVGA, PS/2 input, no hard disk.

- Legacy BIOS: 1024x768x32, VBE double-page scanout ACTIVE, vbe-pageflip backend.
- UEFI x64: 1920x1080x32, software framebuffer backend.
- UEFI IA32: 1920x1080x32, software framebuffer backend.
- All three configurations passed memory, ELF64, Ring 3, scheduler, protection, resource reclamation and GUI IPC self-tests.
- UserProbe execution succeeded and both user GUI applications registered without rejection.
- All three reached interactive scheduling and completed the initial desktop presentation.
- Desktop screenshots and serial logs saved under build/x86_64/.
- Existing test VM was not modified.

PS/2 driver hardening was compiled successfully after these tests. Final runtime regression is required with the rebuilt ISO. Screenshot contents and application interaction have not yet been verified.

### Final production ISO regression

Windows entry point `build.bat grubiso` successfully generates the native x86-64 hybrid ISO. The original i386 GRUB build is retained as `build.bat grubiso32`.

Final tested image: build/x86_64/yuanxiangos-hybrid.iso
- Size: 58,808,320 bytes.
- SHA256: 27F5A3C67C669CE5ECB6F3D04BA44979A2F6B5A12B0A146A87E63571C0BBB62D
- Kernel: ELF64, AMD64, ET_EXEC, entry address 0x101000, no undefined symbols reported by nm.
- ISO packaging verification: four applications and both EFI executables passed.
- Git diff whitespace check: PASS.

Final runtime regression:
- QEMU q35 with PS/2 and xHCI: PASS, PS/2 mouse rate 200 Hz.
- QEMU q35 with i8042 disabled and xHCI enabled: PASS, mouse rate zero, desktop startup continued safely.
- xHCI PCI detection: PASS, vendor 0x1B36 and device 0x000D detected in both QEMU configurations.
- VirtualBox BIOS: PASS, VBE double-page scanout active at 1024x768x32.
- VirtualBox UEFI x64 and IA32: PASS, software framebuffer at 1920x1080x32.
- All final boot configurations passed memory, process, ELF64, protection, scheduler, GUI IPC and UserProbe execution checks.
- VirtualBox keyboard scancode injection was followed by an additional GUI presentation without a reported crash. This does not establish complete keyboard application interaction.
- Native USB host/HID drivers remain unimplemented; PCI controller detection is diagnostic only.

Final runtime logs: final-qemu-standard.log, final-qemu-no-i8042.log, final-vbox-bios.log, final-vbox-efi64.log and final-vbox-efi32.log under build/x86_64/.

### Legacy i386 compatibility

`build.bat grubiso32` successfully rebuilt the legacy i386 kernel and all four applications and verified `build/yuanxiangos.iso`. The x86-64 hybrid image remains separate under `build/x86_64/`.

The physical hardware boot procedure, Rufus DD-mode recommendation, troubleshooting steps and current hardware limitations are documented in `docs/LATTEPANDA_BOOT_GUIDE.md`.

### Compatibility and launcher verification

- Legacy i386 ISO: QEMU with qemu32 CPU and 128 MiB RAM successfully reached the Pacific desktop, passed all boot self-tests and UserProbe execution, and registered both user GUI applications using ABI 0x00030000.
- `run-vbox64.bat`: successfully created and launched the independent YuanxiangOS64-Desktop VM after correcting Windows command quoting in the VM state check.
- The existing legacy test VM remains unchanged.

### Native x86-64 interactive GUI regression

QEMU PS/2 mouse input was injected through the local HMP monitor using the final hybrid ISO at 1920x1080x32.

Confirmed runtime results:
- Counter launched from the Pacific Dock: `[USERAPP] COUNTER PROCESS STARTED`.
- Counter executed native Ring 3 GUI IPC checks: `[COUNTER-USER] CPL3 IPC PASS`.
- ColorDemo launched from the Dock: `[USERAPP] COLORS PROCESS STARTED`.
- ColorDemo SDK startup and rendering: `[COLORS] CPL3 START PASS` and `[SDK] FIRST FRAME PASS`.
- Actual mouse click delivered to the ColorDemo user process: `[COLORS] CLICK PASS`.
- Desktop continued rendering with full, partial and cursor-only presentation paths.
- No CPU exception or explicit failure marker appeared in this session.

The attempted close clicks did not produce process reclamation markers. Application close and resource reclamation require a corrected interaction test before being marked passed. Kernel-level resource reclamation self-tests have already passed.

Evidence: `build/x86_64/final-gui-interaction.log`.

### Final GUI lifecycle acceptance: PASS

The corrected QEMU window-close test confirmed both native ELF64 GUI applications can be launched and closed through actual PS/2 mouse interaction.

- Counter: CPL3 IPC PASS, MEMORY RECLAIM PASS, PROCESS RECLAIMED.
- Colors: CPL3 START PASS, SDK FIRST FRAME PASS, MEMORY RECLAIM PASS, PROCESS RECLAIMED.
- Colors button interaction was independently verified by CLICK PASS in the preceding final-gui-interaction.log session. The subsequent reclamation session did not repeat a successful button click, but independently verified cleanup.
- Together, the two sessions establish application launch, Ring 3 execution, GUI IPC, SDK rendering, mouse event delivery, window closure and application memory reclamation.
- Counter arithmetic button behavior was not independently asserted in these sessions.
- No CPU exception, cleanup failure or memory reclamation failure was reported.

Evidence: build/x86_64/final-gui-interaction.log and build/x86_64/final-gui-reclaim.log.

### Migration completion

YuanxiangOS now has a native AMD64 production kernel and independent ELF64 application toolchain. The x86-64 hybrid ISO is the default output of build.bat grubiso. BIOS, UEFI x64 and UEFI IA32 startup have passed QEMU and VirtualBox validation. Legacy i386 remains buildable and bootable using grubiso32.

Final image: build/x86_64/yuanxiangos-hybrid.iso (58,808,320 bytes).
SHA256: 27F5A3C67C669CE5ECB6F3D04BA44979A2F6B5A12B0A146A87E63571C0BBB62D

Physical LattePanda boot, native USB drivers, physical memory above 4 GiB, Intel GPU acceleration and eMMC installation remain future hardware milestones. They are not claimed as completed by this architecture migration.

The working tree passes git diff --check. No Git commit or push was performed.
