# YuanxiangOS Developer SDK 1.0

Status: Implementation in progress. No release acceptance is claimed.

## 1. Product objective

Enable third-party developers to create, edit, compile and inspect native YuanxiangOS applications using an independently installed Windows SDK and Visual Studio Code. Application development must not require WSL, Linux, YuanxiangOS kernel source, or a running YuanxiangOS instance.

## 2. Architecture and baseline protection

The developer tool stack is separate from the existing L0-L6 operating system architecture:

- D0: Existing YuanxiangOS application runtime.
- D1: Public user-mode SDK and linker contract.
- D2: Native Windows LLVM/Clang/LLD cross toolchain.
- D3: CMake/Ninja, project configuration and generated metadata.
- D4: YuanxiangOS CLI.
- D5: VS Code extension.

Do not modify the kernel architecture, scheduler, syscall ABI, Manifest V2, StartupContext V1, authorization policy, Desktop or Headless execution model. Preserve the existing GCC/WSL build path. Introduce LLVM support as an independent build path. Preserve production kernel and ISO artifacts during SDK testing.

## 3. Binary contract

- AMD64 ELF64 little-endian ET_EXEC, statically linked.
- C++17 freestanding and integer-only execution.
- User image base: 0x0000008000000000.
- System call ABI: 0x00040000.
- Manifest V2: exactly 320 bytes in .yuanxiangos.manifest.
- StartupContext V1: existing ABI, unchanged.
- Entry point: _start.
- No dynamic loader, dynamic linking, unresolved symbols, writable/executable load segments, executable stack, unsupported program headers, or overlapping mapped segments.
- Maximum executable file size: 4 MiB. Runtime image, segment and stack limits remain governed by the existing kernel.
- Page congruence: 4096 bytes.
- Compiler contract retains the existing large code model, no red zone, no exceptions, no RTTI, no stack protector dependency, no implicit host runtime dependency, no PIC/PIE and no floating-point/SIMD usage.
- Debug builds do not imply source-level debugger support.

## 4. Manifest contract

The existing kernel validator remains authoritative. Application IDs must be between 4 and 0x7FFFFFFF and must not conflict with other registered applications. Names contain printable ASCII and must be NUL terminated within 32 bytes. GUI titles fit within 64 bytes. Commands and aliases fit within 32 bytes, begin with a lowercase ASCII letter, and contain only lowercase letters, digits, hyphens and underscores. Aliases must be unique and differ from the canonical command. Maximum aliases: 4. Maximum arguments: 32.

GUI and DualMode applications require SingleInstance, an authorized launch surface flag, valid window sizes and titles. Width range: 152-1920. Height range: 112-1080. Compact dimensions cannot exceed default dimensions. Non-GUI categories have zero window metadata.

Service applications use SupervisorOnly, ServiceMode, no command, no aliases and no arguments. Compiling or packaging a Service does not authorize execution, grant capabilities, enable automatic startup or grant listener ownership. Existing supervisor policy remains authoritative. Internal and Diagnostic categories are reserved and are not third-party project templates.

## 5. Distribution layout

The release contains sdk.json, bin/yuanxiangos.exe, toolchain/, sysroot/include/yuanxiangos/, linker/, cmake/, templates/, examples/, extensions/, docs/ and licenses/. The Windows release carries all required native build dependencies and does not require a separately installed .NET runtime. LLVM resource headers and third-party license notices must accompany the selected toolchain.

The public SDK export is allowlisted. Existing public headers and the linker script are copied from their canonical repository sources instead of maintaining independent ABI definitions. Trusted legacy interfaces and internal service credential/configuration interfaces are excluded from the third-party SDK.

## 6. Developer interface

Commands: doctor, new, build, clean, inspect, pack, sdk version. Project metadata is provided by yuanxiangos.toml. Generated manifests are validated before compilation. Build outputs are isolated from source files. SDK configuration and tool paths do not depend on the current working directory. Commands use structured process arguments and do not invoke arbitrary project-defined shell commands. Build and packaging failures return nonzero exit status.

Project templates: GUI, CLI, DualMode and supervisor-controlled Service. Provide standard CMake entry points, VS Code tasks, compilation database and clangd configuration. The VS Code extension delegates to the same CLI as terminal users.

## 7. Scope exclusions

Online application installation, application stores, remote deployment, remote debugging, self-hosted compilation, POSIX compatibility, general libc and new kernel permissions are not SDK 1.0 requirements. Existing isolated ISO packaging remains the integration test route. Do not disguise copying an executable as installation or claim successful deployment without runtime evidence.

## 8. Acceptance gates

1. Public SDK dependency closure and version consistency.
2. Native Windows LLVM compilation and strict ELF validation.
3. All four templates compile in Debug and Release.
4. Negative metadata, malformed ELF, architecture, unsupported instructions and unresolved-symbol tests.
5. Independent directory build without repository access, WSL or host compiler environment variables.
6. Paths containing spaces and non-ASCII characters.
7. CLI error handling and failed-build artifact handling.
8. VS Code VSIX creation, extension activation and build task execution.
9. Installer and uninstaller verification, preserving user projects and existing SDK versions.
10. Real QEMU execution in Desktop, Headless and SSH where appropriate. Service execution requires an existing explicitly authorized isolated fixture; unapproved Service binaries must remain denied. Do not weaken production policy to pass tests.
11. Original GCC/WSL build and applicable runtime regressions.
12. Protected production artifact hashes unchanged during isolated acceptance.

Record PASS, FAIL or NOT RUN with evidence for each gate. Never infer runtime acceptance from successful compilation alone.

## 9. Implementation evidence: native build milestone

Windows LLVM 23.1.7, Ninja 1.13.2 and CMake 4.3.1 were installed or detected. The existing ColorDemo compiled with native Windows Clang/LLD and the original YuanxiangOS linker script: 10696 bytes, two LOAD segments, Manifest V2 and no unresolved symbols. An initial floating-point/SIMD disassembly screening found no matching instructions. The installed LLVM distribution provides llvm-objdump and llvm-nm but not llvm-readelf; the SDK must not require llvm-readelf.

CMake/Ninja smoke builds succeeded in both configurations: Release NativeSmoke.gapp = 10296 bytes; Debug NativeSmoke.gapp = 25824 bytes. Both passed the host ELF structural check. Native Windows build capability is established; real Ring 3 execution, complete manifest validation, installer, extension and final release acceptance remain pending.

The initial yuanxiangos.toml implementation uses a documented restricted TOML profile with fixed application/build/sdk sections. No arbitrary configuration expressions or shell commands are supported. The generated application ID and maximum argument count are exported to application code through project_metadata.h. Manifest metadata is emitted in a dedicated generated translation unit so all templates share one generator.

## 10. Integrated developer workflow acceptance

- Self-contained .NET 8 Windows x64 CLI published successfully; initial build reported zero warnings and zero errors.
- GUI, CLI, DualMode and Service templates passed all eight native Debug/Release builds in an independent temporary directory. Distribution ZIP generation passed for all four application types.
- VS Code 1.151.1 Extension Host acceptance verified activation, eight registered commands, real build task execution and compilation database generation. EditorSmoke.gapp: 10336 bytes. VSIX packaging passed. Bundled clangd semantic analysis passed independently. Marketplace clangd extension installation failed; full editor language-server integration remains NOT RUN.
- Relocatable SDK development distribution assembled successfully. Isolated installation and uninstallation, duplicate version rejection, existing version preservation, user project preservation and native compilation with a minimal Windows PATH all passed.
- Updated host ELF inspector enforces 16 load segments, 252 image pages and the existing kernel user image boundary including stack guard reservation.
- Independent CLI positive/negative acceptance: 29/29 PASS, including non-ASCII project paths, contaminated compiler environment, invalid project metadata, malformed ELF, incompatible ABI, failed compilation cleanup and source preservation.
- Production artifact baseline before runtime acceptance: kernel SHA256 2C861BB2CA601B264622670EDAC59B90AA3CD27EEA016B9B2251350CB248CCB3; public hybrid ISO SHA256 2092EE225D20EF7142731AEF4176FA83876955F950BF5B926BE42C6A0085F138; private SSH ISO SHA256 A7DA50E2126C93E44C7A5D270DCA4ABBB518FDF77B9CB87269D5C629569CA87A; EFI image SHA256 16FE4943FE2DE16477A5312D84ECA689D16625D0A1DF0FD9B422034FF4A6867D.
- Remaining gates: real QEMU execution of independently compiled applications, complete instruction compatibility screening, GCC/WSL regression, final package reconstruction, license review and full clangd editor integration.

## 11. Native Windows application runtime acceptance

Independent Desktop and Headless hybrid images containing nine unchanged production applications and four Windows SDK applications were successfully packaged and verified. All eight Debug/Release SDK application binaries passed the updated host inspector.

Desktop BIOS QEMU acceptance passed in 23.3 seconds using the existing production kernel: native SDK CLI execution through the real Terminal, DualMode CLI execution, GUI Ring3 startup and first-frame rendering, and rejection of an unauthorized third-party Service. Evidence: build/developer-sdk/runtime/files-input-s53_i3ve. DualMode GUI launch and authenticated Headless SSH execution remain separate acceptance gates.

Additional Desktop BIOS acceptance: independently compiled DualMode GUI launch through Files, first-frame rendering, window closure and process reclamation passed in 19.3 seconds. Evidence: build/developer-sdk/runtime/files-input-p03dywh6. All eight native Debug/Release binaries passed the floating-point/SIMD disassembly screening.

Headless BIOS SSH acceptance passed in 29.2 seconds using independently generated disposable identities and strict host-key verification. Native CLI and DualMode CLI returned exact stdout and exit code zero. Explicit application path execution passed. Remote GUI execution, unapproved Service execution, unauthorized identity and remote service management were rejected. Subsequent CLI execution succeeded. No framebuffer startup, failed self-test or memory reclamation failure was observed. Disposable SSH deployment removed and protected production artifacts unchanged.

The third-party Service template has passed compilation, packaging and unauthorized execution rejection. Positive supervised execution of that newly compiled Service remains NOT RUN pending a suitable existing isolated authorization fixture. No production authorization policy has been relaxed.

## 12. GCC compatibility and compiler runtime support

The original GCC/WSL kernel and build-owned trusted applications compiled successfully in isolated output directories. Existing GCC ColorDemo and DualModeProbe builds and ELF inspection also passed.

The first native LLVM HTTPService link exposed a missing compiler-generated memset dependency. Freestanding compilation and -fno-builtin do not guarantee that the compiler will never emit memory-operation helpers. The Developer SDK therefore includes a minimal integer-only application-side runtime implementing memset, memcpy, memmove and memcmp. The common CMake application helper links this source automatically. Unused routines are removed through section garbage collection. This is not a general-purpose libc, introduces no additional system calls and does not modify the kernel or existing GCC/WSL application build path.

The updated runtime and distribution require renewed template build and packaging acceptance before release.

Minimal memory runtime host tests passed, and the native memory object has no reported unresolved symbols. Native LLVM HTTPService linked successfully (19008 bytes) and passed host ELF inspection. Headless BIOS QEMU HTTP acceptance passed in 30.1 seconds, covering GET/HEAD, fragmented requests, protocol errors, timeout, management isolation and repeated connections. This proves positive supervised Service execution using the existing HTTP service identity and authorization policy. Generic third-party Service registration and authorization remain outside SDK 1.0; the Hello-service template remains unauthorized by default.

The original GCC kernel, build-owned trusted applications, ColorDemo and DualModeProbe compiled successfully in isolated output directories. No kernel source changes were required.

The updated distribution-v2 now contains the minimal memory runtime, updated ELF inspector and latest VSIX. Final distribution acceptance is in progress.

## 13. Final development distribution regression

The distribution-v2 package passed all eight native Windows Debug/Release builds, four application ZIP packaging operations and 29/29 CLI positive/negative tests. Installation and uninstallation regression passed in 153.7 seconds. All eight final binaries passed the floating-point/SIMD disassembly screening.

All four original production artifact SHA256 values remain unchanged. No existing kernel source, syscall ABI, Manifest V2, StartupContext V1, scheduler or Desktop/Headless architecture changes were required.

Marketplace clangd installation is currently blocked by a TLS certificate-chain error: unable to get local issuer certificate. Certificate validation must remain enabled. Core VS Code extension acceptance and independent bundled clangd semantic checks have already passed.

Public redistribution remains gated on third-party license and notice completeness. The present package is suitable for local development acceptance, not yet a publicly approved release.

## 14. Final VS Code integration

Marketplace TLS certificate-chain installation failure was resolved by using the Windows system CA trust store through NODE_USE_SYSTEM_CA=1. TLS validation remained enabled. The official clangd extension v0.6.0 installed successfully in the isolated VS Code acceptance profile.

The final distribution-v2 Extension Host acceptance verified activation, eight registered commands, actual application compilation (EditorSmoke.gapp: 10368 bytes), compilation database generation and configuration of the bundled clangd executable. Full integration evidence is stored in build/developer-sdk/vscode-acceptance/EditorSmoke/extension-acceptance.json. Previous NOT RUN status for clangd extension configuration is superseded by this successful test. The standalone final language-server semantic check is recorded separately.

Final bundled clangd semantic analysis passed with the actual generated compilation database and native Windows cross-compiler configuration: All checks completed, 0 errors. The VS Code integration acceptance gate is complete.

## 15. Final delivery status

Developer SDK 1.0.0-dev functional implementation and local development acceptance are complete.

Distribution directory: build/developer-sdk/YuanxiangOS-SDK-1.0.0-dev-win-x64

Distribution archive: build/developer-sdk/YuanxiangOS-SDK-1.0.0-dev-win-x64.zip

Archive size: 403172991 bytes (approximately 384.5 MiB).

Archive SHA256: 7c8a713c1ced18a2b1edbcf7fdc0457be2affc41a034ef4a87b8a033d104344a

Archive contents were individually verified against the distribution SHA256 inventory. The final named distribution passed isolated installation, independent native application compilation and uninstallation acceptance in 113.5 seconds. Environment transformation tests passed 5/5. Nineteen version-matched third-party notice files were collected with provenance records.

Developer documentation:
- sdk/developer/QUICK_START.md
- sdk/developer/COMPONENTS.md
- sdk/developer/ACCEPTANCE.md

The existing operating system source and original build rules remain unchanged. All four protected production artifact hashes match their original baseline.

The public redistribution gate remains OPEN. The archive is explicitly marked development-only and redistributionApproved=false. Final licensing review and YuanxiangOS distribution terms require owner approval before public publication. Actual persistent user environment mutation was not exercised during isolated acceptance. These remaining release conditions do not prevent local SDK development and testing.

## 16. Licensing and public release policy

YuanxiangOS adopts the closed-source OS, free developer SDK and open application ecosystem model. See docs/LICENSING_POLICY.md for product policy and docs/SDK_PUBLIC_RELEASE_GUIDE.md for the public release workflow.

The proposed first-party licensing scopes are MIT for designated public API headers, templates, linker scripts, build integration and user-mode runtime, and YuanxiangOS Developer SDK License for designated proprietary developer tools. Application developers choose their own application licenses, with no mandatory SDK fee, application royalty or marketplace revenue share. Third-party components retain their original licenses. Existing application authorization and privileged-service restrictions are unchanged.

The release_gate.py module verifies candidate hashes, licensing policy, mandatory license notices and provenance records, content restrictions and review evidence. publish_sdk.py requires a complete authorized review bound to the exact candidate manifest SHA256 before creating a public archive. archive_candidate.py preserves the candidate without modifying its contents or approval state.

Engineering acceptance is complete for YuanxiangOS-SDK-1.0.0-rc2-licensing-win-x64. Fifteen gate unit tests, actual unapproved-candidate rejection, eight native application builds, four application archives, isolated installation/uninstallation and clangd semantic analysis passed. The exact candidate and results are recorded in sdk/developer/licensing/RC2_ACCEPTANCE.md.

The project owner has selected the product model. This is separate from confirming ownership and licensing authority, complete third-party obligations and final approval for the exact candidate. No public approval record has been fabricated. The SDK remains development-only until the authorized review is complete.
