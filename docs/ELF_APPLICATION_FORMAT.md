# YuanxiangOS Independent Application Format

The V2 ELF32/i386 material below is retained as historical architecture documentation. Current applications use native AMD64 ELF64 and Manifest V2. See the current executable format section at the end of this document. Trusted Ring 0 modules remain a separate compatibility contract.

## 1. Objective

Separate application binaries from kernel.bin so that applications can be compiled, packaged and updated independently of the kernel.

The first independently compiled application will be Counter.gapp. The .gapp extension identifies a YuanxiangOS application whose underlying binary format is standard ELF32 rather than a proprietary executable container.

## 2. ELF32 profile

- ELFCLASS32, ELFDATA2LSB, EV_CURRENT.
- Machine architecture: EM_386.
- Executable type: ET_DYN, position-independent image.
- Loadable segments: PT_LOAD.
- Dynamic relocations: ELF32 REL, initially R_386_RELATIVE only.
- No external shared libraries, interpreter, TLS, lazy binding or unresolved imports.
- No executable stack requirement.
- No C++ exceptions, RTTI, static constructors or dependency on host libc.
- Entry point identifies a versioned application query function.
- All file offsets, memory ranges, segment sizes, alignments and relocation targets must be validated before executing application code.
- Reject unsupported relocation types, malformed headers, overlapping load ranges and images exceeding a documented size limit.

## 3. Application metadata

Provide a versioned manifest using fixed-width integer fields and bounded, null-terminated ASCII strings. Include application ID, name, window title, SDK ABI version, default and compact dimensions, icon, visibility flags and application-state requirements.

The initial manifest is returned by the application query entry point after ELF validation and relocation. The executable is therefore trusted before its entry point is called. A future user-mode package manifest must be readable without executing application code.

## 4. SDK ABI

Define an explicit i386 C calling-convention boundary, using extern C for the ELF entry point and fixed-width structures for metadata, events and service calls. Validate ABI version and structure sizes before accepting an application.

V2 runs trusted native code in Ring 0. A compatibility adapter may expose the existing ApplicationContext and AppServices interfaces to port Counter without rewriting its UI logic. These legacy C++ layouts are restricted to the V2 compatibility ABI and must not be treated as a stable user-mode ABI.

The loader owns executable memory. ApplicationManager owns instances and windows. Descriptor strings are copied into kernel-owned storage where necessary. Loaded code and data must remain resident for as long as registered descriptors or callbacks reference them.

## 5. Loading lifecycle

1. Discover an application file under /Applications.
2. Read and validate the ELF32 image.
3. Allocate page-backed contiguous image memory through PhysicalMemory.
4. Copy PT_LOAD contents and zero remaining segment memory.
5. Apply supported relocations using the actual load bias.
6. Validate the executable entry address.
7. Query and validate application metadata and callback addresses.
8. Register an ApplicationDescriptor with ApplicationManager.
9. Launch via the dynamic Dock or Launcher.
10. Release application instance resources on close.
11. Unregister descriptors before reclaiming executable pages, when unload support is available.

Any failure before registration must roll back all loader allocations. Unloading must never leave dangling descriptor strings, callbacks or active instances.

## 6. File system integration

Use GRUB Multiboot modules as the initial application distribution mechanism. Imported modules appear as read-only files under /Applications. Module memory remains reserved by PMM. This permits replacing Counter.gapp and rebuilding the boot media without recompiling kernel.bin.

This is an initrd-style boot-time distribution mechanism, not yet a writable disk filesystem or persistent application installer.

## 7. Security boundary

V2 supports trusted applications only. ELF validation is structural validation, not sandboxing. Ring 0 applications can still access privileged instructions or arbitrary memory. Do not automatically execute arbitrary downloaded third-party binaries.

V3 will introduce independent virtual address spaces, Ring 3 execution, syscall dispatch, user-pointer validation and process-owned resources. That ABI will not expose kernel function pointers.

## 8. Acceptance gates

- Independent ELF32 build with no unresolved imports.
- Inspect ELF headers, program headers, entry point and relocations using readelf.
- Validate manifest ABI version and structure sizes.
- Reject truncated images, invalid offsets and unsupported relocations.
- Verify failed-load allocation rollback.
- Confirm Counter.gapp is absent from kernel static linkage and present as an independent boot module.
- Run Counter through Dock and Launcher with the existing interaction and lifecycle tests.
- Replace only the application binary, repackage boot media, and verify kernel.bin remains byte-for-byte unchanged.

Status: format design established; ABI headers, standalone executable and loader implementation pending.

## 9. First standalone build results

Counter.gapp has been independently compiled using GCC 15.2.0 and GNU ld 2.46, without linking kernel objects.

- Output: build/applications/Counter.gapp
- ELF class: ELF32, little-endian, System V.
- Type: ET_DYN, machine: EM_386.
- Entry point: 0x20B0.
- Program headers: 7, including 4 PT_LOAD segments.
- Image virtual address range: 0x00000000 through 0x00005000 (exclusive).
- Page alignment: 4096 bytes.
- Writable and executable segments are separate.
- No PT_INTERP, PT_TLS, unresolved symbols or dynamic relocations in the current Counter binary.
- Dynamic tags: SYMBOLIC, HASH, STRTAB, SYMTAB, STRSZ, SYMENT, FLAGS and NULL.

Validated compatibility structure sizes on i386:

| Structure | Bytes |
| --- | ---: |
| HostInfo | 40 |
| Manifest | 148 |
| Callbacks | 32 |
| ModuleInfo | 180 |
| Application | 4 |
| ApplicationContext | 16 |
| AppServices | 56 |
| AppEvent | 44 |
| DrawContext | 16 |
| ApplicationDescriptor | 76 |

The standalone build passed. The existing kernel-linked Counter remains active until the loader and boot-file integration are verified. Runtime loading and relocation handling have not yet been tested.

## 10. Loader implementation and baseline verification

Implemented ElfLoader and ModuleManager in kernel/loader/. The loader validates ELF headers, program headers, supported segment ranges, entry points and dynamic relocation records. It allocates physical pages, copies file-backed segments, zeroes remaining memory, applies R_386_RELATIVE relocations and releases image allocations on failure.

ModuleManager implements versioned ABI negotiation, manifest validation, executable-range callback validation, descriptor registration and unloading at a quiescent application boundary. Runtime execution of a real external module is still pending.

The synthetic loader self-test passed in QEMU with 32, 64, 128, 256 and 512 MiB RAM. Tests covered segment loading, BSS initialization, relative relocation, malformed ELF rejection, allocation rollback and 32 repeated load/unload cycles. All five configurations reported PMM, HEAP and ELF SELF TEST PASS followed by MEM READY.

Segment permissions are currently validated metadata, not hardware-enforced protection. Independent modules remain trusted Ring 0 code until V3.

## 11. Real external module integration results

Counter is no longer linked into kernel.bin. The independently built Counter.gapp is included in the GRUB ISO at /boot/apps/Counter.gapp and passed to YuanxiangOS as a Multiboot module. FS exposes the binary at /Applications/Counter.gapp.

All five QEMU RAM configurations (32, 64, 128, 256 and 512 MiB) passed PMM, HEAP, ELF and MODULE self-tests, followed by successful registration of the external application.

Observed values:

- Application binary size: 18300 bytes.
- AppId: 4.
- ABI version: 131072 (0x00020000).
- Loaded image address: 10944512.
- Loaded image size: 20480 bytes (5 physical pages).
- Discovered applications: 1.
- Registered applications: 1.
- Rejected applications: 0.
- Multiboot flags: 0x00001A6F.

The module self-test verifies execution of the real query entry point, ABI compatibility, descriptor registration, duplicate rejection, unloading and restoration of physical-page statistics. ISO verification confirms that the independent application file matches the original build artifact.

Remaining V2 acceptance gates: actual Counter window callbacks and interaction regression, and independent application replacement with unchanged kernel.bin. The application is still trusted Ring 0 native code, not an isolated user-mode process.

## 12. Independent application acceptance

The external Counter.gapp passed the QEMU desktop interaction and lifecycle regression, including Dock and Launcher startup, count changes, reset, invalid clicks, state preservation and close/reopen.

Independent update validation also passed. Counter was temporarily rebuilt with its manifest name changed to Counter2, packaged into a separate test ISO and successfully registered by the unchanged kernel.

SHA256 verification:

- Kernel: be96d3d0c9095347fb801e4fadf021586436d544c55628bc69312a1897e335e6
- Original application: 6965be9dcdf2d6029c0c51385249d943486bb1d471e49c61e77b5023ff92b3eb
- Updated application: e7bbd13bb34da0c4299c856c352f1b8d8176c709b537f95aced73f658aff472b

The kernel hash remained unchanged. Original application source and build artifacts were restored, and the production ISO was not replaced during the update test.

V2 baseline acceptance is complete. Application distribution is independent of kernel compilation, but execution remains in trusted Ring 0. V3 will introduce hardware-enforced user-mode isolation.

## Current production application format

The current production application format is static little-endian ELF64 ET_EXEC for native AMD64 (EM_X86_64), using syscall ABI 0x00040000 and a pointer-free 320-byte Manifest V2 in the .yuanxiangos.manifest section. The SDK linker places executable images at 0x0000008000000000 with separate RX and RW load segments. Applications execute in private Ring 3 address spaces. The obsolete ELF32/i386 runtime is unsupported. The trusted AMD64 native module ABI 0x00050000 remains a separate compatibility contract and does not authorize arbitrary Ring 0 application execution.

SDK packaging no longer depends on runtime GRUB wildcard expansion. sdk/build/package_iso.py generates explicit module statements from the supplied binary list, stages files in a fresh directory, validates the generated configuration and compares all extracted ISO payloads byte-for-byte before publishing the image.

Application registration no longer requires Counter-specific kernel code. A second independent GUI application and an independently modified version of that application have both passed real QEMU GUI pixel assertions without recompilation of the kernel. See YUANXIANGOS_SDK.md for the current format, toolchain and packaging contract.

### Unified registration and execution policy

Manifest V2 describes six application categories (Gui, Cli, Service, DualMode, Internal and Diagnostic), explicit execution modes, launch policy, argument limits, canonical command and up to four aliases. Registration validates executable identity, metadata and command uniqueness without executing application code.

Ordinary launch supports only GUI and CLI modes of Gui, Cli and DualMode applications. SupervisorOnly metadata cannot grant capabilities or establish executable trust. Services and reserved categories require independent trusted supervisor authorization and provisioning.

CLI and DualMode unified entry points receive StartupContext V1, containing an 80-byte fixed header and bounded argument, environment and working-directory data within a maximum 4096-byte image. GUI-only applications may retain their existing parameterless entry point. See YUANXIANGOS_SDK.md for public examples.

Production packaging retains an explicit nine-application payload list. StartupProbe, StdioProbe and DualModeProbe are independent acceptance/reference applications and are not automatically included in public or private production images. Private SSH provisioning material is restricted to explicitly authorized deployment images.

## Current application extension

The canonical application extension is now `.xap`. See XAP_APPLICATION_FORMAT.md for the current AMD64 ELF64 and Manifest V2 contract. Earlier sections retain their original historical implementation and acceptance records.
