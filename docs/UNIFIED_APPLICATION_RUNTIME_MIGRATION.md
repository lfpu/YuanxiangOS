# Unified Application Runtime and AMD64-only Migration

## 1. Pre-migration artifact protection baseline

Recorded on 2026-12-30 before implementation. Existing working tree contains extensive staged and unstaged changes; these must be preserved.

| Artifact | SHA256 |
|---|---|
| build/x86_64/kernel.bin | BBAB6FDCD24E4A60BC5BD71DC7D810D164216B223E01154234DDA65CA2F44814 |
| build/x86_64/yuanxiangos-hybrid.iso | C2378AE396779A1944489D9900EE1876EAA38FB1B361D4E4F93642E6395608E5 |
| build/ssh-deployment/test/yuanxiangos-hybrid-private.iso | FA1C618F434BACD225A895530EFA45BD780C85D7F4C8311251924FF881ADDCCA |

Do not overwrite these artifacts during migration acceptance. Do not invoke the legacy clean target, which deletes the entire build directory. Keep SSH identity material private and unchanged. Isolated builds must account for application outputs and generated trusted digests as well as kernel OUT; overriding kernel OUT alone is insufficient.

## 2. Existing execution architecture

- ApplicationManager is coupled to GUI hosting, windows and adapter callbacks. Registry and instance capacities are both 16.
- UserApplication bridges registered immutable filesystem entries to isolated GUI processes.
- Application discovery scans /Applications and currently excludes internal programs and services using explicit filesystem identities.
- Manifest V1 is a 136-byte pointer-free ELF section designed around GUI applications. Its validator requires desktop visibility flags and valid window dimensions.
- Process::Manager creates native ELF processes in private address spaces. Existing limits are 16 processes, 256 owned pages, four user stack pages and four kernel stack pages. Preserve scheduler and lifecycle contracts.
- ShellWorker is authenticated against a build-owned SHA256 digest, creates owner-bound PTY endpoints and receives the slave endpoint as its first native entry argument. It must not inherit management capabilities.
- TTY provides eight sessions, 2048-byte queues, 512-byte bounded transfers, partial writes, readiness notifications and peer-close EOF semantics.
- Shell::Session currently implements built-in commands with a private working directory and no generic external application execution.
- Service Manager has a sealed registry, independent service authorization and serialized lifecycle control. It must remain the authority for service activation and privileged configuration.

## 3. AMD64-only boundary

Remove standalone i386 kernel and user application targets, ELF32 execution paths, i386 syscall ABI 0x00030000 and obsolete compatibility branches. Preserve native AMD64 syscall ABI 0x00040000 during the architecture-only migration; any later incompatible startup ABI change must be explicitly versioned.

Preserve BIOS support, IA32 UEFI firmware support for compatible AMD64 hardware, GRUB i386-pc and i386-efi dependencies, Multiboot2 protected-mode entry, AP real/protected-mode trampolines, hardware register widths and fixed-width protocol structures. These are not independent i386 operating-system runtime paths.

Trusted native ELF64 module loading is distinct from ELF32 compatibility. Do not remove its current acceptance coverage as an incidental architecture cleanup.

## 4. Unified execution boundary

The new registry will describe validated executable identity and application type without requiring a window. Execution Manager will coordinate process creation, startup context, instance ownership and rollback. GUI hosting remains a presentation adapter. Service lifecycle and capability authorization remain supervisor-owned. Manifest metadata cannot grant privileges.

Use generation-bound process identity and existing management leases for asynchronous lifetime operations. Preserve TTY ownership, wait registry behavior, file-view restrictions and resource reclamation.

## 5. Acceptance policy

Migrate incrementally, compile and test each boundary independently. Negative tests must cover rejected architectures, malformed manifests, invalid addresses, duplicate registrations, unauthorized launch modes and failed startup cleanup. Final acceptance must include BIOS, UEFI, Pacific, Headless and SSH regression coverage. Compare protected artifact hashes before release publication.

Status: initial source reconnaissance and artifact hash capture completed; detailed dependency inventory and isolated output routing verification remain in progress.

## 6. Build dependency inventory

- Standalone i386 build: root Makefile, linker.ld, legacy build.bat actions, build.sh and legacy VirtualBox launch scripts.
- Architecture-specific implementations: elf_loader.cpp, loader_test.cpp, user_elf_loader.cpp, user_manifest.cpp, process.cpp, virtual_memory.cpp, gui_ipc.cpp, idt.cpp and gdt.cpp. Check active references before deleting.
- Shared loader headers require inspection before removing elf32.h; preserve native ELF64 structures and malformed ELF rejection tests.
- SDK user_app.mk and apps/counter/Makefile default to i386. Migrate defaults to x86_64 and reject unsupported architectures while preserving explicit OUT overrides.
- Keep Counter.gapp native ELF64 ET_DYN trusted module acceptance and its required compatibility interface until intentionally migrated; compatibility_v1.h is not exclusively an i386 interface.
- package_iso.py currently supports both architectures and defaults to i386. Restrict OS payloads to ELF class 2, machine 62 and Multiboot2 while preserving all fixture authorization and private deployment checks.
- Keep BOOTIA32.EFI and i386-efi/i386-pc GRUB components because firmware architecture does not determine the native kernel execution architecture.

## 7. Isolated build routing

Dry-run verified kernel OUT=build/unified-runtime/baseline/kernel and TRUSTED_APPS_OUT=build/unified-runtime/baseline/applications. Terminal, LogViewer and ShellWorker recursive build commands receive the isolated absolute application output directory. Both generated trusted digest headers reference only isolated application payloads.

The general apps and ISO targets still contain production application paths. Do not invoke them for migration acceptance until their output routing has been isolated. Build the kernel baseline independently first.

## 8. Pre-migration compilation gate: PASS

- Isolated AMD64 kernel compilation and linking completed successfully with lwIP enabled in 29.2 seconds.
- Terminal, LogViewer and ShellWorker were compiled into the isolated application directory.
- GRUB Multiboot2 validation passed.
- Independent verify_elf64.py validation passed: Valid AMD64 ELF64 ET_EXEC kernel.
- Baseline kernel: build/unified-runtime/baseline/kernel/kernel.bin.
- Baseline trusted applications: build/unified-runtime/baseline/applications.

Source reconnaissance and pre-migration compilation baseline are complete. Runtime regression acceptance remains mandatory before release.

## 9. AMD64-only implementation progress

- Removed independent ELF32 loaders, manifest parser, process execution, virtual memory, GUI IPC, IDT/GDT implementations and legacy i386 entry/linker files.
- SDK defaults to AMD64 and explicitly rejects ARCH=i386. Native Ring3 syscall ABI remains 0x00040000; trusted native module ABI remains 0x00050000.
- Preserved AMD64 locked user-memory transfers, ELF rejection tests and trusted native Counter module compatibility.
- Windows and Linux build entry points now select AMD64. Global destructive cleanup is disabled.
- Isolated clean compilation and BIOS ISO packaging passed in 34.7 seconds, with eight verified application payloads.
- Acceptance image: build/unified-runtime/compile-verification/yuanxiangos.iso.
- Remaining gates: architecture branch inventory cleanup, negative architecture validation and QEMU runtime regression. Final deployment packaging acceptance remains a separate milestone.

### Architecture migration protection gates

- Production kernel and both protected ISO SHA256 comparisons: PASS (3/3 unchanged).
- Explicit ARCH=i386 SDK build rejection: PASS.
- Explicit --arch i386 ISO packaging rejection: PASS, no rejected image generated.
- Next gate: boot newly compiled isolated AMD64 images under QEMU and reuse existing runtime assertions without weakening acceptance conditions.

### BIOS runtime regression: PASS

The new test_amd64_only_qemu.py harness reused the existing runtime assertions against independently compiled kernel and application payloads. All four BIOS scenarios passed: Pacific and Headless, each with networking enabled and disabled. Total execution time was 59.7 seconds. No production ISO or host disk was attached.

### AMD64 firmware and runtime regression: PASS (12/12)

- Legacy BIOS: 4/4, 59.7 seconds.
- x64 UEFI: 4/4, 232.0 seconds.
- IA32 UEFI: 4/4, 236.6 seconds.
- Each firmware profile exercised Pacific and Headless with networking enabled and disabled.
- Existing process, scheduler, TTY, ShellWorker, user-memory isolation and resource reclamation assertions remained unchanged.
- IA32 firmware compatibility is preserved without retaining an independent i386 kernel.
- Evidence: build/unified-runtime/compile-verification/*.log.

### Files GUI regression investigation

The first supplemental GUI run reached successful launch and memory reclamation for CounterUser, ColorDemo and Terminal. The subsequent rejection assertion failed at row 5 because the current eight-application package contains LogViewer at that position. Serial evidence confirms LogViewer registration, trusted read-only authorization, initial query, service-control rejection and first-frame rendering. This indicates an outdated fixture row mapping rather than an unauthorized service launch. The test must explicitly exercise LogViewer as the fourth GUI application and retain rejection checks for actual diagnostic, internal and service executables. GUI acceptance remains pending until the corrected test passes.

### Pacific Files regression: PASS

Corrected the acceptance fixture mapping to reflect the current eight-application package. LogViewer is the fourth registered GUI application, not a rejected service executable. Real QEMU pointer interaction passed for all four GUI applications, six icon categories, trusted LogViewer read-only authorization, service-control rejection, process reclamation and non-desktop launch rejection.

Execution time: 67.1 seconds.
Evidence: build/unified-runtime/compile-verification/files-input-g6_qky95/.

### AMD64-only migration gate: PASS

- BIOS, x64 UEFI and IA32 UEFI runtime regression: 12/12.
- Pacific Files interactive regression: BIOS and x64 UEFI passed, including four GUI applications, six icon categories, authorization and reclamation.
- UEFI Files evidence: build/unified-runtime/compile-verification/files-input-zjcql76y/ (68.8 seconds).
- Static audit of kernel, SDK and application source found no remaining explicit i386 compilation flags, ELF32 implementation references or obsolete 32-bit ABI version constants.
- Existing production artifacts remain protected. Final deployment packaging and comprehensive regression are reserved for milestone 12.

## 10. Application Manifest V2 migration

Existing Ring3 manifests are GUI-specific. Four GUI applications currently declare Manifest V1: CounterUser, ColorDemo, Terminal and LogViewer. Background services, internal ShellWorker and diagnostic executables currently use special launch paths. Manifest V2 must describe these categories without granting capabilities, exposing internal executables to ordinary launchers or allowing applications to bypass supervisor authorization.

### Manifest V2 design contract

- Keep the manifest pointer-free, fixed-width and explicitly versioned. Reject V1 instead of silently interpreting its layout as V2.
- Define distinct application types: GUI, CLI, Service, DualMode, Internal and Diagnostic. Internal and Diagnostic are reserved execution categories, not ordinary shell commands.
- Separate supported execution modes from launch policy. GUI and CLI entry selection must be explicit for dual-mode applications.
- Use bounded canonical command names and aliases, with deterministic syntax validation. Global name and alias uniqueness belongs to the subsequent unified registry.
- Validate GUI metadata only for GUI-capable applications. Non-GUI applications must not advertise window dimensions, desktop visibility or window controls.
- Describe argument acceptance explicitly. Argument copying and address validation belong to the subsequent startup ABI implementation.
- Service and internal metadata never grant listening authority, management capabilities, privileged filesystem views or automatic startup. Existing supervisor and executable-identity checks remain mandatory.
- Existing ELF64 diagnostic fixtures and trusted Ring0 Counter module have separate execution contracts. Preserve their isolation while migrating applicable metadata; do not expose them to ordinary application launch paths.
- Preserve existing application IDs, names and GUI window defaults. Keep syscall ABI 0x00040000 unchanged during this metadata-only milestone.

### Manifest V2 implementation progress

- Fixed 320-byte metadata structure, version 2, with four bounded command aliases, six application categories, explicit execution modes and launch policies, and a maximum of 32 startup arguments.
- All 19 Ring3 application entry translation units now declare Manifest V2. The trusted Ring0 Counter module retains its separate native module ABI.
- Existing GUI IDs and window dimensions are preserved. Services, internal workers and diagnostic executables use SupervisorOnly metadata without public command aliases.
- Validation rejects V1, malformed sizes, unknown application types, invalid execution modes, unsupported flags, excessive arguments, malformed commands and duplicate aliases.
- Independent compilation and first BIOS runtime regression passed (4/4, 55.8 seconds).
- Remaining gates: binary-level validation of all migrated executables, explicit metadata enforcement at supervised launch boundaries, host-side negative tests and interactive GUI regression.

### Manifest V2 desktop acceptance: PASS

Both desktop BIOS logs contain the Manifest self-test PASS marker and all four expected GUI registrations. Real Files interaction, six icon categories, trusted capabilities, service-control rejection and application reclamation passed in 67.5 seconds.
Evidence: build/unified-runtime/manifest-v2/files-input-saa6rrmo/.

### Manifest V2 native host acceptance: initial 9/9 PASS

The new user_manifest_v2_host_test.cpp executes the actual kernel Manifest and ELF64 validators on compiled applications. Nine binaries passed parsing, unique application ID checks, V1 rejection and nonzero reserved-field rejection. The full validator self-test also passed.

Verified IDs: CounterUser=4, ColorDemo=5, Terminal=6, LogViewer=20, HTTPService=100, ShellWorker=110, UserProbe=200, NetworkProbe=201, NetworkServerProbe=202.

Remaining: ten SSH, TLS and update executables require isolated binary compilation and validation. Supervisor launch-boundary enforcement and full metadata acceptance are still in progress.

### Manifest V2 binary and supervisor validation

- All 19 Ring3 application binaries compiled and passed native Manifest parsing in a single inventory test.
- Global application IDs are unique across these 19 executables.
- All binaries passed V1 rejection, reserved-field rejection, mismatched supervisor ID rejection and cross-category rejection.
- Added metadata constraints before process creation in HTTP, SSH, ShellWorker, TLS, WebManagement, network diagnostics, runtime diagnostics and signed update execution paths.
- Existing executable identity, cryptographic signature, configuration ownership and listener authorization policies remain independent of metadata validation.
- Normal kernel compilation passed. Specialized fixture compilation and runtime acceptance must be completed before declaring this milestone finished.

### Supervisor boundary regression progress

- TLS runtime runner and signed update execution supervisor syntax checks passed with their fixture macros enabled.
- Seven network and SSH diagnostic branch syntax checks passed.
- After integrating supervisor metadata checks, the four normal BIOS runtime scenarios passed again in 55.7 seconds.
- WebManagement fixture and SSH service fixture specialized compilation remain pending. Actual HTTP/SSH service operation and specialized TLS/update runtime acceptance must be distinguished from syntax-only verification.

### Manifest V2 HTTP and specialized compilation acceptance

- HTTP BIOS runtime regression: 6/6 PASS in 131.8 seconds.
- Pacific and Headless each validated enabled, default-off and conflicting boot policies.
- Existing HTTP protocol, connection deadline and management isolation assertions were preserved.
- WebManagement and SSH service fixture syntax checks passed with their original authorization macros and generated headers.
- SSH packaging correctly rejected the initial temporary directory outside build/ssh-deployment. The test was corrected to use build/ssh-deployment/manifest-v2-acceptance with disposable subdirectories. No packaging security restriction was relaxed.
- Full TLS and signed update runtime regression remains pending; syntax validation is not equivalent to runtime acceptance.

### Manifest V2 SSH runtime acceptance: PASS (4/4)

- BIOS Pacific and Headless: 2/2, 56.5 seconds.
- x64 UEFI Pacific and Headless: 2/2, 236.0 seconds.
- Authorized authentication, strict host identity, rejected keys and users, interactive PTY, shared ShellSession, remote management permission denial and session recovery passed.
- Private deployment packaging retained its original security boundary. Temporary deployment directories and test identities are managed by the existing disposable test lifecycle.

### Artifact protection after SSH acceptance: PASS

All three protected production artifact SHA256 values remain unchanged. All disposable SSH deployment directories were reclaimed.

The remaining specialized TLS, WebManagement and signed update fixtures enforce dedicated output directories. Their runtime acceptance must preserve these restrictions. Use independent copies of the required project inputs and generated fixture dependencies rather than weakening build or packaging authorization rules or replacing historical acceptance artifacts.

### Manifest V2 specialized TLS runtime: PASS (4/4)

Independent source workspace: build/unified-runtime/manifest-v2/specialized-workspace. Original fixture path restrictions and ISO authorization checks remain unchanged. Required license files were copied and verified by hash.

TLS kernel and wolfSSL probe compiled and packaged successfully. Desktop and Headless both passed hardware RNG available and unavailable scenarios. All four processes exited successfully with zero faults and passed lifecycle reclamation checks. Runtime acceptance took 8.4 seconds.

Remaining specialized gates: WebManagement HTTPS and signed update execution.

### WebManagement runtime regression: scheduling defect identified

The latest BIOS diagnostic run confirms successful executable identity validation, Manifest V2 validation, configuration provisioning, capability assignment, clock binding and listener authorization. The ownership acceptance subsequently fails with SERVICE DISPATCHED BEFORE PROBE COMPLETION.

The existing fixture assumes that FIFO publication alone prevents the legitimate service from executing before the supervisor observes completion of the unauthorized ownership probe. That assumption is not a reliable synchronization boundary. The corrective implementation must establish an explicit execution gate, preserve all unauthorized-access assertions and retain configuration ownership by the legitimate service PID before the probe executes. Do not remove the zero-dispatch assertion or relax any authorization checks.

Current status: Manifest V2 remains in progress. WebManagement and signed update execution runtime gates remain outstanding.

### Deferred process launch gate: implementation and validation

- Added scheduler Prepared state without changing existing state values or default immediate-launch behavior.
- Added generation-bound, one-shot start_prepared operation. Prepared tasks remain outside runnable queues and support termination and reclamation.
- Integrated deferred ELF creation and trusted start_prepared into the AMD64 Process Manager.
- WebManagement now binds configuration, clock and listener authority before the ownership probe executes, and releases the service execution gate only after successful denial checks, configuration preservation and probe reclamation.
- SMP scheduler host acceptance: 14/14 PASS, including deferred launch, cancellation, duplicate start rejection and stale handles.
- Desktop BIOS/e1000 WebManagement real TLS acceptance: PASS. Unauthorized configuration/time/inspect/control/listen and live foreign SocketPeer operations denied. Legitimate configuration and TLS connection preserved. Login rejection, successful login, authenticated status, logout, subsequent unauthorized access, 25 additional TLS connections and supervisor cleanup passed.
- Manifest V2 migration remains in progress pending remaining WebManagement platform coverage and signed update execution acceptance. All fixture credentials and synthetic UTC remain restricted to isolated acceptance images.

### WebManagement cross-platform acceptance progress

- Desktop BIOS/e1000: PASS.
- Headless BIOS/e1000: PASS.
- Desktop AMD64 UEFI/e1000: PASS.
- Headless AMD64 UEFI/e1000: PASS.
- Hybrid ISO packaging initially encountered a filesystem Errno 5 while copying GRUB i386-efi/modinfo.sh. Windows and WSL SHA256 matched, isolated shutil.copy2 verification passed, and the subsequent hybrid packaging completed successfully without source changes or relaxed verification.
- Remaining: VirtIO network acceptance and signed update execution runtime validation.

### WebManagement runtime acceptance completed

Desktop and Headless AMD64 UEFI/VirtIO acceptance both PASS. Combined WebManagement runtime acceptance: 6/6 across Desktop/Headless BIOS e1000, UEFI e1000 and UEFI VirtIO. Each configuration passed real Ring3 TLS, foreign socket ownership denial, login/logout authorization, 25 additional sequential TLS connections and supervisor cleanup. Deferred execution gate regression resolved. SMP scheduler host acceptance remains 14/14.

The remaining specialized Manifest V2 runtime gate is signed Ring3 A/B update execution. Production deployment authority and full OS Secure Boot are outside this fixture acceptance claim.

### Signed update execution regression progress

- Generated three independent signed AMD64 executable fixtures for releases 41, 42 and 43, each 8952 bytes. OpenSSL Ed25519 signature verification passed; temporary private keys removed.
- Dedicated execution kernel built successfully with Manifest V2 and deferred process launch support. Multiboot2 validation passed. Required execution supervisor and signature verifier symbols present; legacy storage fixture entry absent.
- Desktop BIOS: 15/15 real boot stages PASS, including bounded trials, rollback, tampered executable rejection, independent recovery, candidate confirmation and confirmed B-slot execution after reboot. Full-disk comparisons passed.
- Evidence: build/unified-runtime/manifest-v2/specialized-workspace/build/phase74-update/update-execution-q2v2cjoz.
- Remaining: Headless BIOS and Desktop/Headless AMD64 UEFI acceptance.

- Headless BIOS signed execution: 15/15 boot stages PASS; full-disk comparisons passed. Evidence: build/unified-runtime/manifest-v2/specialized-workspace/build/phase74-update/update-execution-xi1yws1k.
- Combined signed execution BIOS acceptance: 30/30. Desktop UEFI packaging encountered a recurring filesystem Errno 5 during GRUB module copy. Runtime UEFI acceptance remains pending. No security policy relaxation is permitted.

### Signed update execution runtime acceptance completed

- Desktop BIOS: 15/15 PASS. Evidence: update-execution-q2v2cjoz.
- Headless BIOS: 15/15 PASS. Evidence: update-execution-xi1yws1k.
- Desktop AMD64 UEFI: 15/15 PASS. Evidence: update-execution-q1uyvfms.
- Headless AMD64 UEFI: 15/15 PASS. Evidence: update-execution-6o3d5xib.
- Combined signed Ring3 execution acceptance: 60/60 real boot stages. All full-disk comparisons passed.
- Hybrid packaging now avoids unnecessary per-file GRUB metadata copying and verifies copied module contents. Twelve subsequent hybrid images packaged successfully. All fourteen Desktop/Headless execution images have verified UEFI boot entries.
- Remaining before Manifest V2 milestone closure: negative packaging policy tests and protected baseline hash validation.

## Milestone 3 closure: Manifest V2 migration COMPLETED

Acceptance summary:
- Manifest V2 executable validation: 19/19 Ring3 binaries.
- Runtime boot regression: BIOS 4/4; Files launch passed.
- HTTP runtime: 6/6; SSH runtime: 4/4; TLS RNG: 4/4.
- SMP scheduler metadata: 14/14, including explicit deferred launch.
- WebManagement real HTTPS: 6/6 platform configurations.
- Signed Ring3 update execution: 60/60 real boot stages; full-disk comparisons passed.
- Update execution packaging policy: 15/15.
- WebManagement packaging policy: 8/8.
- Original kernel.bin, yuanxiangos-hybrid.iso and SSH private deployment ISO SHA256 baselines verified unchanged.

All planned Manifest V2 migration gates have passed. Production update and WebManagement deployment authority remain unchanged. Acceptance fixtures must never be distributed.

## Milestone 4: Unified Application Registry and Execution Manager

Status: IN PROGRESS.

Separate application discovery and immutable executable identity from GUI presentation and window lifecycle. Establish a shared registry and execution policy for GUI, CLI, Service, DualMode, Internal and Diagnostic applications. Preserve trusted native module isolation, supervisor-only service launch, executable digest checks and generation-bound process ownership. Existing GUI adapters remain compatible during incremental migration. No filename-based authority or duplicate executable registration is permitted.

### Unified Registry foundation

Implemented a fixed-capacity 32-entry Ring3 application catalog independent of GUI presentation. Registration validates ELF and Manifest V2, records immutable executable identity with SHA256, rejects duplicate IDs/images and conflicting primary commands or aliases across GUI and CLI applications. Ordinary execution policy checks mode, argument limits, supervisor exclusion and executable identity. Supervisor identity matching alone grants no authority.

Host acceptance 3/3 PASS using real Terminal and HTTPService ELF images and metadata-only CLI test variants. Capacity, stable entries, transactional rejection, tampered executable denial and cross-category command collision checks passed. Runtime integration remains in progress.

### Shared registry runtime integration progress

- Added presentation-independent executable discovery immediately after FS and EmbeddedFs initialization, before Desktop/Headless divergence.
- Removed the duplicate GUI-private executable registry. GUI descriptors now reference stable shared registry metadata.
- GUI execution revalidates the registered executable identity and ordinary launch policy before creating a deferred process.
- GUI IPC attachment and existing trusted executable capability checks must succeed before releasing the scheduler execution gate.
- Integrated AMD64 kernel compilation and Multiboot2 validation passed at build/unified-runtime/registry/kernel/kernel.bin.
- Runtime boot, GUI lifecycle, centralized execution ownership and supervisor integration remain pending. CLI and DualMode execution are not yet enabled.

### Registry integration first boot regression

Desktop BIOS boot reached READY DESKTOP, but runtime probe rejected the packaged executable manifest. Registry discovered seven Ring3 applications, accepted two (Terminal and ShellWorker), and rejected five (UserProbe, CounterUser, ColorDemo, SSHService and HTTPService). Independent host validation confirmed that build/applications/x86_64/UserProbe.gapp fails Manifest V2 parsing and differs from the previously validated isolated binary.

This demonstrates fail-closed registry validation. The immediate correction is isolated, complete application rebuilding with matching trusted digests and pre-packaging Manifest validation. Do not accept legacy manifests, bypass registry checks or weaken runtime probe assertions. GUI lifecycle acceptance remains pending.

### Shared registry Desktop BIOS integration acceptance

- Rebuilt all nine application artifacts in build/unified-runtime/registry/applications, including the trusted native Counter module. All eight Ring3 binaries passed Manifest V2 validation (8/8).
- Terminal, LogViewer and ShellWorker SHA256 identities match the generated kernel trust headers.
- Files acceptance image builder now supports an explicit application directory and includes LogViewer.
- Desktop BIOS Files acceptance PASS: four GUI applications launched through real pointer input, single-instance activation, keyboard launch, non-desktop rejection and process memory reclamation.
- Trusted Terminal service management and read-only LogViewer capabilities preserved. Background diagnostic execution and reap passed.
- Evidence: build/unified-runtime/registry/files-input-d9ncixqw.
- Remaining: centralized Execution Manager ownership and supervisor launch migration, Headless integration and cross-platform regression.

- Desktop AMD64 UEFI Files acceptance: PASS. Evidence: build/unified-runtime/registry/files-input-k8m3fxrd. Combined shared registry GUI integration acceptance: BIOS and UEFI 2/2.

### Execution Manager ownership design

The shared registry owns immutable application metadata. The Execution Manager will own process launch transactions and execution records independently of presentation objects. Existing supervisors retain their authorization and provisioning responsibilities. Preparation creates a registered but undispatched process; commit releases its scheduler gate only after resource provisioning succeeds. Cancellation retains ownership until successful termination and reclamation. Ordinary GUI and future CLI launches enforce manifest instance policy, while supervised workers and diagnostics retain their existing supervisor-specific concurrency policies. No new userspace launch authority is introduced at this stage.

### Execution Manager transaction validation

Host transaction acceptance 3/3 PASS with real Manifest V2 executable metadata and a deterministic simulated process backend. Covered deferred preparation, single-instance enforcement, failed commit, exit status preservation, stale PID rejection, creation failure, cancellation retry, retained ownership and capacity limits.

GUI launch and destruction now use ExecutionManager::prepare, commit and cancel. The public runtime loop retries explicitly cancelled transactions even after their presentation objects are destroyed. Existing GUI attachment and trusted capability provisioning remain required before execution. Desktop BIOS integration regression passed. Supervisor migration and Headless integration remain outstanding.

### Supervised execution integration progress

HTTPService, SSHService and ShellWorker now prepare processes through the shared Execution Manager. Existing supervisor-specific configuration, listener ownership, trusted ShellWorker digest and TTY endpoint checks remain mandatory before execution commit.

Execution Manager host regression 3/3 PASS, including reclamation after supervisor provisioning failure before commit. HTTP Desktop/Headless BIOS acceptance 6/6 PASS across enabled, default-off and conflicting boot policies. SSH interoperability and ShellWorker dedicated acceptance remain pending.

### Remaining supervisor migration progress

RuntimeProbe, TLSProbe, network diagnostic runner and WebManagement now use shared Execution Manager preparation, commit and reclamation. Raw machine-code security probes retain their dedicated test process interfaces. Signed disk-backed update execution retains its independent signature verification and execution policy.

WebManagement post-migration Desktop/Headless BIOS acceptance: 2/2 PASS, including configuration ownership, deferred launch, foreign socket rejection, real HTTPS authentication and supervisor cleanup. HTTP acceptance logs independently confirm shared registry discovery in both presentation modes with seven registered Ring3 applications and zero rejections. ShellWorker positive wait/cancellation/reclamation markers passed in all six HTTP boot configurations.

- TLSProbe Execution Manager integration: 4/4 PASS across Desktop/Headless and available/unavailable hardware entropy. All processes exited successfully with zero faults. Entropy-unavailable behavior remains fail-closed.

- Registry/Execution Manager SSH BIOS acceptance: Desktop and Headless both PASS (exit 0, 63.1 seconds). Verified nine packaged applications, authorized SSH, strict host identity, rejected unauthorized keys/users and remote service management, interactive PTY, shared ShellSession and session recovery. Disposable deployment identities only; existing private deployments remain untouched.

- Registry/Execution Manager SSH x64 UEFI acceptance: Desktop and Headless both PASS (exit 0, 163.8 seconds). Combined BIOS/UEFI SSH acceptance 4/4 PASS. Direct ELF creation audit found only ExecutionManager, underlying process implementation, UserProbe lifecycle tests and the signed-update execution supervisor. Preserve the signed-update authorization boundary pending separate review.

- Registry ShellWorker negative identity acceptance: BIOS and x64 UEFI 2/2 PASS. Modified same-name ELF rejected, resources reclaimed, independent Ring3 lifecycle checks passed and Headless runtime remained ready. Original kernel and ShellWorker payload verified unchanged. Negative image isolated under build/unified-runtime/registry/shell-worker-negative; never distribute or deploy.

- Final Registry Files regression: BIOS and x64 UEFI 2/2 PASS (56.7s and 59.8s). Both verified six native icon categories, real pointer-driven launch of four desktop applications, resource reclamation and non-desktop execution rejection. Nine application payloads verified during hybrid ISO packaging. Acceptance kernel SHA256 matches the SSH-tested Registry kernel. Protected artifacts unchanged.
- Direct process reaping audit: Web ownership and peer probes use raw create_test_process and retain their corresponding low-level reaping; Web service itself uses ExecutionManager. Signed update execution retains its independent cryptographic verification and journal authorization boundary. Neither path grants ordinary applications additional authority.

- Registry milestone protected artifact verification: all three original SHA256 baselines match exactly. Default kernel BBAB6FDCD24E4A60BC5BD71DC7D810D164216B223E01154234DDA65CA2F44814; ordinary hybrid ISO C2378AE396779A1944489D9900EE1876EAA38FB1B361D4E4F93642E6395608E5; existing private deployment ISO FA1C618F434BACD225A895530EFA45BD780C85D7F4C8311251924FF881ADDCCA. No production artifact replacement authorized or performed.

### Milestone 4 completion: Unified Application Registry and Execution Manager
- Shared immutable executable registry, command namespace, execution policy and deferred execution transactions implemented independently of Desktop UI.
- Standard host regression entry added: `make -C tests/x86_64 OUT=../../build/unified-runtime/registry/host-tests unified-application-runtime-test`. Registry 3/3 and Execution Manager 3/3 PASS, compiled with warnings as errors.
- Final acceptance: Files BIOS/UEFI 2/2, SSH Desktop/Headless BIOS/UEFI 4/4, HTTP 6/6, ShellWorker identity rejection 2/2, Web BIOS 2/2 and TLS RNG 4/4 PASS. All three protected artifact hashes match the original baselines.
- Milestone 4 complete. Ordinary CLI/DualMode execution remains intentionally disabled until the startup ABI is implemented. Legacy supervisor entry parameters and signed-update authorization remain preserved.

### Milestone 5: Ring3 startup ABI
- Introduce a versioned, bounded startup context containing application identity, execution mode, argc/argv, cwd, environment and execution context handles.
- Serialize arguments into private user memory before releasing the Prepared scheduler gate. No kernel addresses or borrowed host pointers may be exposed.
- Preserve AMD64 System V stack alignment and existing GUI/service entry compatibility, including ShellWorker RDI endpoint provisioning.
- Validate argument counts, lengths, address arithmetic, stack boundaries, null termination, failure rollback and actual Ring3 exit status before enabling ordinary CLI execution.

- Startup ABI V1 host serialization acceptance 3/3 PASS. Verified 80-byte context layout, private argument/environment copies, null-terminated vectors, bounded string and aggregate sizes, invalid mode/count/path rejection and address overflow rejection. Manager injection requires Scheduler Prepared state and preserves System V stack alignment. Actual Ring3 execution remains pending.

- First Startup BIOS Desktop execution confirmed actual Ring3 startup argument/environment validation, exit status and resource reclamation PASS. Full runtime acceptance initially failed at legacy TTY integration. Identified an overly restrictive ELF stack-pointer assumption in configure_tty_endpoint that rejected flat test processes. Corrected the compatibility guard to reject only the new startup stack layout, retaining legacy endpoint ownership and pre-dispatch checks. Full regression remains mandatory before milestone completion.

- Startup ABI BIOS acceptance after legacy TTY compatibility fix: 4/4 PASS (52.6 seconds). Desktop/Headless with and without networking all passed actual Ring3 startup arguments, environment, cwd, exit status 73, resource reclamation and existing runtime regression requirements. Ten application payloads verified in both hybrid images; protected artifacts unchanged.

- Startup ABI x64 UEFI acceptance 4/4 PASS (66.9s); IA32 UEFI booting AMD64 kernel acceptance 4/4 PASS (66.7s). Combined BIOS/x64 UEFI/IA32 UEFI runtime matrix 12/12 PASS. Desktop and Headless, network enabled and disabled, all completed mandatory startup and legacy runtime checks. Guest firmware compatibility verified; physical LattePanda hardware acceptance remains separate.

### Milestone 5 completion
- StartupContext V1, bounded argv/envp serialization, cwd, execution identity, private user-memory copies, Prepared-only injection and CLI execution transactions implemented.
- Combined host regression 9/9 PASS; actual Ring3 startup and complete runtime regression 12/12 PASS. All twelve serial logs independently verified exactly one startup success marker and no startup failure marker. Three protected SHA256 baselines unchanged.
- Stream/context handle fields are reserved and currently zero for ordinary CLI launches until trusted resource provisioning is implemented. cwd is startup metadata, not yet a relative-path resolution policy. Legacy GUI and supervised entry contracts remain compatible.

### Milestone 6: Standard streams and descriptor lifecycle
- Introduce process-local standard descriptors 0/1/2 with independently enforced read/write direction and trusted pre-dispatch binding.
- Reuse existing owner-checked TTY transport, bounded transfers, readiness waits and generation-safe wakeup machinery. Preserve existing VFS file tokens and legacy ShellWorker ABI.
- Require actual Ring3 tests for partial transfers, backpressure, EOF, invalid buffers, cross-process access, close behavior and exit/fault/termination cleanup.

- StandardStreams host acceptance 3/3 PASS. Verified atomic endpoint binding, foreign ownership rejection, descriptor direction checks, bounded transport, partial writes, backpressure, shared endpoint alias closure, EOF and exact endpoint reclamation. Kernel syscall integration and actual Ring3 acceptance remain pending.

- Standard stream execution transaction implemented with three independently owned TTY transports, process-local descriptors 0/1/2, Prepared-only binding and rollback on partial allocation failure. Combined host acceptance 13/13 PASS (8.8s): Registry 3/3, Execution Manager 4/4, StartupContext 3/3 and StandardStreams 3/3. Actual Ring3 standard stream syscall acceptance remains pending.

- Standard streams BIOS runtime acceptance 4/4 PASS (49.7s). Actual Ring3 standard descriptor operations, direction checks, invalid buffer rejection, blocking readiness, backpressure, partial writes, independent stderr, EOF and exit reclamation passed in Desktop and Headless with and without networking. Both hybrid images verified with 11 applications; protected artifacts unchanged.

- Standard streams x64 UEFI acceptance 4/4 PASS (63.3s), IA32 UEFI acceptance 4/4 PASS (58.2s). Combined BIOS and UEFI runtime matrix 12/12 PASS. Additional standard descriptor fault, blocked termination and timeout-specific acceptance remains pending.

### Milestone 6 completion
- Process-local stdin/stdout/stderr descriptors 0/1/2, trusted Prepared-only binding, independent TTY transports and StandardRead/StandardWrite/StandardWait/StandardClose syscalls implemented.
- Combined host acceptance 13/13 PASS. Expanded Ring3 runtime matrix 12/12 PASS: BIOS 55.0s, x64 UEFI 69.3s, IA32 UEFI 56.2s.
- Independently audited all 12 serial logs: 48 required standard stream success markers, covering transport, blocking readiness, partial writes, EOF, actual UD2 fault cleanup, blocked termination and real PIT timeout reclamation. No standard stream failure markers.
- Both hybrid images contain 11 verified applications. All three original protected SHA256 baselines remain unchanged.

### Milestone 7: Terminal unified command execution
- Preserve existing built-in commands and trusted management authorization. Resolve ordinary external commands through the shared Application Registry rather than a hard-coded executable list.
- Implement bounded argument parsing, command/alias resolution, PATH lookup and session-owned execution transactions.
- Connect CLI standard streams to the foreground Terminal session; support responsive output, input forwarding, exit status, Ctrl+C cancellation and Ctrl+D EOF without blocking the desktop event loop.
- GUI launches must use existing trusted desktop dispatch and must not grant management capabilities based on command names or manifest metadata.

- Shell argument parser host acceptance 3/3 PASS. Bounded 128-character command lines and 33 argv entries, quoted arguments, empty arguments, escaped characters and relocatable pointer-free storage implemented. Invalid syntax and unsupported pipeline/redirection/background operators are rejected transactionally. No command substitution or implicit shell execution.

- Dynamic shell command resolution host acceptance 4/4 PASS alongside existing Registry tests. Manifest commands, aliases, default /Applications search path, absolute/relative executable paths, argument restrictions, supervisor rejection and modified executable identity rejection verified. PS/2 left/right Ctrl tracking added for Ctrl+C/Ctrl+D; actual GUI input acceptance remains pending.

- Foreground execution proxy and SDK syscalls 75-79 integrated with verified Terminal identity. Launch relationships use caller-owned monotonic handles, bounded capacity and trusted main-context execution.
- Terminal now supports dynamic command and alias enumeration, TAB completion, external CLI/GUI dispatch, session cwd propagation, nonblocking foreground streams, Ctrl+C cancellation and Ctrl+D EOF. Existing management authorization and ordinary ShellWorker execution are retained.
- Fixed SDK output directory normalization so relative and absolute explicit OUT values share dependency targets, while default application output retains the x86_64 directory convention.
- Enhanced real keyboard foreground acceptance passed on BIOS (39.7s), x64 UEFI (42.3s) and IA32 UEFI (42.2s). Independently verified 24 required evidence markers across the three logs, including exact input and EOF, exit statuses 75/76/130, fault isolation, missing executable rejection, relative executable lookup, log management and Terminal memory reclamation.
- Remaining before milestone closure: explicit GUI command dispatch and dynamic TAB completion runtime acceptance, improved launch-error presentation, and idle polling efficiency review.
- All three protected production artifact SHA256 baselines remain unchanged. The isolated hybrid image contains 11 verified applications.

### Milestone 7 completion
- Added conditional GUI idle callbacks: Terminal returns to event-driven WaitEvent when no foreground relationship is active. Active foreground execution uses bounded two-tick polling.
- Launch failures now display descriptive errors and signed error codes rather than unsigned integer representations.
- Final expanded real keyboard QEMU acceptance passed on BIOS (43.8s), x64 UEFI (46.2s) and IA32 UEFI (46.4s). Verified dynamic TAB completion, existing GUI instance activation through the term alias, signed missing-command error -2, exact stdin and EOF, cancellation, fault isolation, relative lookup, management regression and Terminal reclamation.
- Final isolated hybrid ISO contains 11 verified applications. Evidence directories: files-input-qmwiox3h, files-input-58p__tqd and files-input-wqm_mash under build/unified-runtime/terminal.
- Milestone 7 completed. SSH and Headless integration remains the next milestone; background jobs, pipelines, redirection and DualMode remain deferred.

### Milestone 8: SSH and Headless unified CLI runtime
- Reuse the verified ShellWorker as the per-session execution frontend. Keep remote command execution restricted to ordinary CLI applications through a dedicated supervisor-granted capability, separate from local GUI launch authority.
- Never grant SSH sessions or their CLI children ServiceInspect, ServiceControl, LogInspect or local GUI launch authority implicitly.
- Unify SSH exec, PTY shell and non-PTY shell command routing, preserving per-session cwd, argument parsing, exit status and bounded stream transport.
- Retain the explicitly authorized serial management console as a separate administrative interface. Headless CLI execution must not depend on Pacific GUI initialization.
- Verify session teardown, disconnect cancellation, stale handle rejection and resource reclamation. Existing SSH service currently handles connections sequentially; concurrent connection support must not be assumed from session isolation alone.

- Restricted CliApplicationLaunch capability added for digest-verified ShellWorker processes. GUI dispatch and command enumeration remain capability-filtered; remote workers do not inherit management permissions.
- ShellWorker protocol V2 host acceptance passed: 900 valid and 16,776,316 rejected type/length combinations, incremental frame fragmentation, binary payloads, zero-length controls and version rejection. Protocol integration and real SSH runtime acceptance remain pending.

- Initial Headless BIOS SSH unified CLI acceptance passed in 30.9s. Verified real CLI timeout exit 75, UD2 fault exit 134, unknown command exit 127, GUI command rejection exit 126, independent stdout/stderr, public-key authentication and management permission isolation.
- Fixed regression caused by expanded SSH output queues exceeding the existing 16 KiB Ring3 stack budget. Separate stdout/stderr queues now each use 4096 bytes, retaining the original combined 8192-byte payload budget without increasing system-wide stack allocation.
- Remaining: interactive CLI input/EOF, cancellation, disconnect reclamation, session cwd isolation, output backpressure and Desktop/UEFI regression.

- Extended Headless BIOS SSH acceptance passed in 34.0s. Binary host stdin pipes independently verified exact abc+LF input, channel EOF, separate stdout/stderr and Ring3 exit status 76. Windows text-mode CRLF conversion was isolated as a test harness issue; guest byte validation remains unchanged.

- Headless BIOS disconnect recovery and 30-second SSH soak passed in 67.9s. After terminating the client during a blocked CLI command, subsequent authenticated execution succeeded. Two soak samples and the final comparison retained identical memory counters (Total 524160 KiB, Free 502772 KiB, Allocated 9768 KiB, Reserved 11620 KiB) and persistent process identities. This establishes post-disconnect stability; direct before/after disconnect resource comparison remains required.

- Desktop BIOS unified SSH CLI acceptance passed in 40.9s, including exact before/after physical memory and persistent process comparison following disconnection of a blocked CLI application. GUI launch denial remains effective even when Pacific is available.

- Extended Headless BIOS acceptance passed in 39.3s. Non-PTY shell preserved cwd across consecutive commands and a fresh authenticated session started at root. Exact physical memory and persistent process identities matched before and after blocked CLI disconnection.

- Headless BIOS interactive foreground acceptance passed in 41.7s: actual SSH PTY input forwarding, Ctrl+D EOF, Ctrl+C cancellation, shell recovery and exact disconnect resource reclamation.

- Extended Desktop BIOS acceptance passed in 42.3s, including explicit SSH cancellation exit status 130, PTY foreground input and EOF, non-PTY session cwd isolation and exact disconnect resource reclamation.

- Extended host output acceptance passed with warnings as errors: independent binary stdout/stderr including embedded NUL bytes, SSH extended data type 95/code 1, shared channel credit, zero-window backpressure, partial credit recovery, per-stream FIFO, CRLF conversion and transport failure handling. Added bounded completion-time channel draining; runtime regression remains required.

- BIOS Desktop and Headless combined regression passed 2/2 in 89.5s after completion-time output draining was implemented. Exact stdin/EOF, independent stdout/stderr, cancellation status 130, fault recovery, remote GUI denial, session cwd isolation and disconnect resource reclamation remain verified. Actual zero-window completion behavior still requires a dedicated runtime fixture.

- SSH unified CLI runtime firmware matrix passed 6/6: BIOS Desktop/Headless 89.5s, x64 UEFI Desktop/Headless 201.9s, IA32 UEFI Desktop/Headless 200.0s. All cases passed authentication, permission isolation, independent standard streams, interactive cancellation, EOF, session cwd isolation and exact disconnect resource comparison. Dedicated runtime backpressure acceptance remains pending.

- Sustained-output Headless BIOS acceptance passed in 45.2s. StdioProbe B verified exact 65536-byte stdout and 65536-byte stderr payloads, additional LIVE marker, delayed host reads and exit status 77. Host-side delayed reads alone do not prove that the SSH channel window reached zero; explicit window exhaustion remains a separate acceptance condition.

- Long-running CLI regression resolved by separating authentication/channel setup deadlines from the active command lifetime and counting actual SSH packets rather than idle polling iterations. Active commands retain a 30000-tick execution limit and bounded 1000-tick transport operations. Headless BIOS extended acceptance passed in 58.9s, including a real 1200-tick sleep, exact output and exit status 78.

- Capability-filtered dynamic CLI catalog implemented in ShellWorker help. Headless BIOS acceptance passed in 58.9s: ordinary CLI commands are discoverable, while GUI and supervised applications remain excluded. All extended CLI lifecycle and resource reclamation tests passed.

- Rechecked all three protected production SHA256 hashes after milestone 8 integration; all match the original baselines. No production replacement performed.
- Windows and WSL environments do not currently provide Paramiko. Explicit zero-window runtime acceptance will use existing OpenSSH where possible, with guest-side transition evidence rather than assuming delayed host reads prove channel-window exhaustion.

- Dedicated actual SSH zero-window acceptance passed on Headless BIOS in 309.0s using the existing OpenSSH client. StdioProbe W generated 12288 blocks of 256 bytes per stream. The host withheld reads until the guest confirmed zero channel credit with pending output, resumed reads, verified window recovery, compared all 6291456 payload bytes plus the four-byte LIVE marker, and required exit status 77. No additional dependencies or increased kernel stack allocation were required.

### Milestone 8 completion
- Final SSH firmware matrix 6/6 PASS: BIOS 123.7s, x64 UEFI 230.1s, IA32 UEFI 226.7s, each covering Desktop and Headless.
- Verified restricted CLI authority, dynamic command discovery, independent standard streams, persistent per-session cwd, PTY cancellation status 130, EOF, fault isolation, long-running commands and exact disconnect resource reclamation.
- Dedicated zero-window stress acceptance passed with one observed exhaustion and one recovery transition. Evidence preserved in zero-window-stress-bios.log. Optional regression entry: --unified-cli --zero-window-stress --mode headless.
- Concurrent SSH connection execution is not claimed; existing sequential connection handling remains unchanged.
- Milestone 8 complete. Next milestone: bounded background jobs, pipelines, redirection and DualMode execution.

### Milestone 9: bounded jobs, pipelines, redirection and DualMode
Initial source audit: TTY supports eight sessions, eight endpoints per owner, 2048-byte queues and 512-byte transfers. StandardStreams currently accepts only child-owned slave endpoints. Existing three-session-per-process provisioning cannot support arbitrary pipeline depth within these limits. Investigate transactional stream topology before changing capacities. VFS currently exposes read-only backend operations; output redirection must use an explicitly bounded writable storage scope without granting persistent-device authority or modifying protected mounts. Preserve existing parser behavior for ordinary commands; introduce a separate compound-command parser with transactional validation. DualMode requires explicit execution-mode selection and a compatible startup entry contract. Implementation and acceptance remain pending.

- Compound-command parser implemented in sdk/include/yuanxiangos/shell_pipeline.h. Host acceptance 4/4 PASS with -Wall -Wextra -Werror. Supports up to three stages within the existing 128-byte command limit, quoted operators, input/output/append redirection and trailing background marker. Invalid syntax is rejected without retaining a partial execution plan. Runtime integration remains pending.

- Direct pipeline stream transport host acceptance 3/3 PASS; existing standard-stream acceptance 3/3 PASS. Prepared-only trusted binding permits a producer-owned master endpoint exclusively for stdout. Ordinary binding remains slave-only. Verified foreign ownership rejection, descriptor direction isolation, bounded backpressure, EOF, queued data preservation and exact endpoint reclamation.

- ExecutionManager::prepare_pipeline implemented and isolated AMD64 kernel build passed in 35.3s. Supports two or three prepared CLI stages, validates every application before allocation, connects adjacent child-owned endpoints directly, and provides independent stderr transports. A pipeline of N stages requires 2N+1 TTY sessions, allowing three stages within the existing eight-session pool without increasing capacity. Preparation failures close session-owned peers and cancel prepared children. Runtime transaction rollback, execution-gate release, cancellation and exact resource reclamation acceptance remain pending.

- Extended ExecutionManager host transaction acceptance 6/6 PASS in 5.7s. Two/three-stage preparation gates, direct stream topology, invalid startup rollback, partial TTY capacity allocation rollback and complete endpoint reclamation verified. Existing single-process transaction tests remain passing. Next: shared job lifecycle integration and real Ring3 pipeline acceptance.

- Initial Headless BIOS integration: two-stage Ring3 pipeline passed exact 65536-byte stdout, aggregated stderr and exit status 82. Three-stage pipeline returned 126 before execution. Resource audit identified a nine-session requirement including seven pipeline transports, one stderr aggregator and one SSH ShellWorker control transport, exceeding the original eight-slot TTY pool. Increase the fixed global pool to 12 sessions while retaining eight endpoints per owner and existing queue/transfer capacities. Additional static queue payload storage is 16 KiB plus session metadata. Capacity rejection and rollback tests must be adjusted to exercise the new actual boundary. Three-stage runtime acceptance remains pending.

- Twelve-session TTY capacity correction verified. ExecutionManager host acceptance 6/6 PASS, TTY bounded core acceptance PASS, isolated kernel build PASS in 50.7s. Headless BIOS SSH integration PASS in 69.6s: two-stage and three-stage Ring3 pipelines each delivered exactly 65536 stdout bytes, aggregated independent stderr and preserved final-stage exit status 82. Binary stdin, EOF propagation, invalid pipeline rejection without partial execution and subsequent execution recovery passed. Ordinary SSH CLI regression also passed. Background jobs, redirection, DualMode and dedicated pipeline cancellation acceptance remain pending.

#### Background job implementation policy
Retain the global four execution-relationship limit and twelve TTY sessions. Target at most one foreground and two background relationships per session owner, subject to actual resource availability. Background jobs receive immediate stdin EOF and bounded output drainage, with owner-scoped job handles, status inspection, cancellation and release. No detached execution surviving session termination, no arbitrary PID control, and no GUI or supervisor authority escalation. Preserve ordinary foreground input, exit status and SSH backpressure semantics. Implementation and acceptance pending.

- Background job kernel relationship quotas and immediate stdin EOF implemented. Shared SDK BackgroundJobs client and Desktop Terminal integration compiled successfully. Terminal supports trailing &, jobs, cancel-job JOB_ID, independently drained output and completion notifications. Desktop acceptance script now includes concurrent foreground/background execution, EOF and cancellation checks. Runtime acceptance and SSH background integration remain pending.

- Desktop BIOS background-job acceptance PASS in 73.1s. Verified real keyboard submission, independent foreground completion while a background job remained active, immediate background stdin EOF, owner-scoped cancellation with exit status 130 and subsequent foreground recovery. Existing foreground lifecycle regression passed. Evidence: build/unified-runtime/jobs/files-input-wts3dx_2. Independent desktop.iso verified with ten applications and no SSH private-key configuration. SSH background integration remains pending.

#### SSH background integration constraints
Reuse the session-scoped BackgroundJobs lifecycle. Background output and completion notifications must not be interpreted as foreground command completion. Preserve bounded channel backpressure and binary stream integrity. Idle SSH sessions must service background output without an unbounded queue or continuous busy polling. Session disconnect must reclaim all owned jobs. Non-interactive exec must not create detached jobs that survive channel closure. Review protocol compatibility before enabling background submission remotely.

- SSH protocol audit: existing V2 supports seven frame types and 256-byte payloads. Synchronous Client and AsyncCommand currently assume exclusive ownership of response frames until command completion. To avoid interleaving background events with ordinary command responses, introduce explicit session-scoped job management and bounded pull-based background output collection. Keep V2 framing and existing foreground binary transport unchanged initially. Interactive SSH may retain jobs within the authenticated worker lifetime; standalone SSH exec must reject background submission. Background output remains bounded by existing TTY queues until collected, with no unbounded buffering.

- SSH background diagnostic: ordinary PTY pwd round trip succeeded, but background submission closed the SSH connection with client exit 255. Disassembly showed a 12952-byte command_session local stack frame. Isolated compound parsing and builtin classification into non-inlined helpers, reducing the main frame to 11976 bytes, saving 976 bytes without increasing the existing Ring3 stack allocation. Build passed. Runtime confirmation of the suspected stack-pressure cause remains pending.

- After SSH stack-frame reduction, background submission and running-state inspection succeeded, and the concurrent foreground pipeline returned to the shell prompt without disconnecting. The remaining test failure is at contiguous payload matching in PTY output, where stdout and stderr may interleave. Preserve exact binary comparison in the already passing non-PTY tests; validate PTY completion separately with explicit stream-aware evidence. SSH background acceptance is not yet complete.

- SSH Headless BIOS background integration acceptance PASS in 73.8s. Verified interactive background submission, running-state inspection, concurrent foreground pipeline with exact payload preservation, cancellation, explicit bounded collect-jobs output collection and immediate background stdin EOF. Existing two/three-stage pipelines, binary streams, ordinary CLI and foreground lifecycle regression remain passing. The V2 worker protocol and 16 KiB Ring3 stack allocation are unchanged. Dedicated background disconnect reclamation, standalone exec rejection and quota acceptance still require explicit tests. Redirection and DualMode remain pending.

- Extended SSH background lifecycle acceptance PASS in 85.8s. Verified two-job session quota, distinct handles, rejection of a third job, cancellation of both jobs, standalone exec background rejection without resource leakage, and exact process/memory reclamation after disconnecting a session with an active background job. All existing pipeline and foreground SSH regression checks passed. Evidence: background-lifecycle-bios.log. Background job lifecycle sub-milestone accepted for Desktop BIOS and Headless BIOS. Remaining milestone 9 work: redirection, DualMode, dedicated pipeline cancellation and final regression matrix.

#### Redirection implementation policy
Implement input redirection through the caller's existing read-only file view, normalized relative to the session cwd. Validate paths before process execution and retain bounded file handles until EOF or cancellation. Preserve partial-write progress and avoid exposing redirected stdin as an interactive endpoint. Output replacement and append will use a bounded session-owned temporary file store with explicit capacity checks and transactional publication. Reject writes to protected application, boot and service-configuration paths. Do not grant arbitrary persistent-device write access. Redirection implementation and acceptance remain pending.

- Input redirection foundation compiled successfully; existing ExecutionManager host transaction acceptance remains 6/6 PASS. Input files are opened through the actual caller's FileView, and redirected stdin uses a kernel-owned transport rather than a hidden user-owned endpoint. Bounded transfer state preserves partial writes and closes resources on EOF, failure, cancellation and relationship cleanup. Runtime input-redirection acceptance remains pending. Output redirection has not yet been enabled.

- Input redirection Headless BIOS integration acceptance PASS in 89.1s. Verified exact embedded README bytes through single-process, two-stage and three-stage execution, absolute and relative paths, client stdin isolation, EOF propagation, invalid file/directory rejection, GUI rejection and exact process/memory reclamation. ExecutionManager host acceptance remains 6/6 PASS. All existing SSH background-job, pipeline and ordinary foreground regression checks passed. Evidence: input-redirection-bios.log. Remaining milestone 9 work: bounded output replacement/append, DualMode, dedicated pipeline cancellation and final regression matrix.

- Volatile redirect store host acceptance 4/4 PASS in 5.3s. Fixed limits: eight global files, two files per session owner, 65536 bytes per file, 1 MiB committed/staging payload storage. Verified path confinement to /tmp, owner isolation, transactional replacement, append, concurrent writer rejection, overflow rollback, binary integrity and owner reclamation. Runtime integration remains pending.

- Output redirection integrated into single-process and pipeline execution. Kernel-owned stdout transports drain bounded chunks into transactional temporary storage; publication requires normal zero-status completion and EOF. Cancellation, faults, overflow and failed launch discard pending output. Temporary input is session-owned and reader-pinned; concurrent replacement and append are rejected while readers are active. Process teardown revokes temporary storage ownership. Extended redirect-store host acceptance 5/5 PASS, including reader quota and stable-content checks. Existing probe exit contracts remain unchanged; lowercase p/r probe modes provide zero-status producer/copier acceptance. Runtime output-redirection acceptance remains pending.

- Output redirection Headless BIOS SSH acceptance PASS in 99.0s using freshly rebuilt isolated kernel and StdioProbe. Verified session-owned replacement, append, exact readback, nonzero-exit rollback, protected-path rejection, pipeline output publication at exactly 65536 bytes, and overflow rollback preserving committed data. Existing background jobs, input redirection, two/three-stage pipelines, PTY cancellation, authentication and disconnect resource reclamation regression checks passed. Earlier runtime failure used stale build artifacts and is superseded by this successful execution. Remaining milestone 9 work: DualMode, dedicated pipeline cancellation and final regression matrix.

#### DualMode execution
- DualMode applications now use StartupContext V1 for both GUI and CLI entry. Desktop presentation selects GuiMode, while shell command resolution selects CliMode. Legacy GUI entry points remain unchanged. Cross-mode SingleInstance ownership is enforced by ExecutionManager. Supervisor authority is never derived from DualMode metadata.
- Independent DualModeProbe (AppId 302) compiled successfully. ExecutionManager host acceptance 7/7 PASS. Isolated Headless BIOS SSH acceptance PASS in 104.6s, including DualMode command name, alias, explicit executable path, argument validation, pipeline execution and resource reclamation. Existing jobs and redirection regression checks passed. Real desktop GUI acceptance remains pending.

- DualMode Desktop BIOS GUI acceptance PASS in 67.4s. Real Files pointer input launched the shared DualModeProbe ELF in GuiMode with StartupContext V1, verified first-frame rendering, repeated launch activation without duplicate process creation, and exact memory reclamation. Existing four desktop application launch regressions passed. Evidence: build/unified-runtime/jobs/files-input-8bmijoh3. Independent hybrid ISO verified with 12 applications; protected production artifacts unchanged. Local Terminal DualMode CLI acceptance remains pending.

- DualMode local Terminal Desktop BIOS acceptance PASS in 72.9s. Verified CLI execution of the shared DualMode executable with exit status 0 and no GUI instance creation. Existing foreground, background, cancellation, EOF and management regressions passed. Evidence: build/unified-runtime/jobs/files-input-gooaifre. DualMode implementation and initial host, Desktop BIOS and Headless BIOS acceptance are complete. Remaining milestone 9 work: dedicated pipeline cancellation and final regression matrix.

- Dedicated pipeline cancellation Headless BIOS SSH acceptance PASS in 105.8s. Verified Ctrl+C cancellation of blocked two-stage and three-stage pipelines, subsequent CLI recovery, actual SSH exit status 130, and cancellation of an active output transaction without changing previously committed file contents. Existing background, redirection, DualMode and disconnect reclamation regression checks passed. Remaining milestone 9 work: dedicated pipeline disconnect acceptance and final BIOS/x64 UEFI/IA32 UEFI regression matrix.

- Final milestone 9 SSH regression matrix: Desktop BIOS and Headless BIOS PASS (225.3s combined). Dedicated three-stage pipeline disconnect verified exact process/memory reclamation, pending redirect isolation and successful subsequent authenticated CLI execution. BIOS matrix 2/6 accepted; x64 UEFI and IA32 UEFI remain pending.

- Final milestone 9 SSH regression matrix: Desktop x64 UEFI and Headless x64 UEFI PASS (382.9s combined). Pipeline execution, cancellation, transactional redirection, background jobs, DualMode and disconnect reclamation remain accepted. Cumulative matrix 4/6 PASS. Only IA32 UEFI remains pending.

- Final milestone 9 SSH regression matrix: Desktop IA32 UEFI and Headless IA32 UEFI PASS (374.4s combined). Final matrix 6/6 PASS: BIOS 225.3s, x64 UEFI 382.9s, IA32 UEFI 374.4s. ExecutionManager host acceptance 7/7 and Redirect Store host acceptance 5/5 remain accepted. Dedicated Desktop BIOS GUI and local Terminal acceptance also passed. Bounded background jobs, two/three-stage pipelines, transactional redirection, DualMode execution, cancellation and disconnect resource reclamation are accepted. Milestone 9 complete. Unified runtime migration progress: 9/12. Next milestone: unified SDK and reference applications.

### Milestone 10: unified SDK and reference applications

- Added public startup_view.h and stdio_stream.h without changing kernel syscall numbers, StartupContext V1 or Manifest V2 layouts.
- Unified SDK host acceptance 6/6 PASS with -Wall -Wextra -Werror: bounded startup access, malformed context rejection, partial output, buffered input with Hangup and EOF, timeout across tick wrap, peer closure and invalid arguments.
- DualModeProbe and StdioProbe migrated to shared SDK helpers and independently compiled. Existing application IDs, commands and policies preserved. Real Ring3 acceptance and developer documentation remain pending.

- Milestone 10 independent hybrid Desktop ISO packaged and verified with 12 applications in build/unified-runtime/sdk/desktop.iso. Protected artifacts unchanged. ColorDemo, StdioProbe and DualModeProbe rebuilt with the current public SDK.
- Headless BIOS SSH acceptance using the new --sdk build selector: PASS in 112.6s. All existing job, pipeline, redirection, cancellation and exact resource reclamation assertions passed with the updated SDK applications. GUI and local Terminal acceptance and SDK documentation remain outstanding.

- Local Terminal BIOS acceptance PASS in 73.6s: DualMode CLI without GUI launch, concurrent foreground/background execution, immediate background EOF, cancellation status 130 and subsequent foreground recovery.
- Desktop Files BIOS acceptance PASS in 68.5s: six native icon categories, four desktop applications, DualMode GUI StartupContext, single-instance activation, non-desktop rejection and reclamation. All three current SDK reference applications have now passed real Ring3 acceptance. Remaining milestone 10 gate: complete and verify public developer documentation.

- Public SDK developer guide updated to native AMD64, Manifest V2, StartupContext V1, current build paths, application categories, descriptor semantics and bounded transfer examples. Historical SDK acceptance results explicitly separated from current instructions. Both extracted GUI and CLI C++ documentation examples passed native AMD64 syntax validation with -Wall -Wextra -Werror.
- Milestone 10 complete: host acceptance 6/6, independent reference application compilation 3/3, documentation examples 2/2, verified 12-application hybrid ISO, Headless SSH 112.6s, local Terminal 73.6s and Desktop Files GUI 68.5s. No syscall ABI changes or production artifact replacement. Unified runtime migration progress: 10/12.

### Milestone 11: security boundaries and lifecycle acceptance

- Added ordinary Ring3 CLI security diagnostic scenario S to StdioProbe. Verified denial of all five application management syscalls, PID-based cancellation denial, oversized 64-bit descriptor/event/timeout/length arguments, reserved syscall arguments and invalid user pointers.
- Independent Headless BIOS security acceptance PASS in 119.2s. Three repeated security probes each verified exact process and memory reclamation. Existing SSH authentication, pipeline, cancellation, redirection and disconnect regression assertions passed.
- Remaining security gates: cross-session execution ownership, stale handles, faulted output transaction rollback and final security coverage review.

- Security acceptance investigation confirmed that the current SSH service synchronously completes one authenticated connection before accepting the next. The simultaneous second-connection test failed during banner exchange, not at the application authorization boundary. No security PASS is attributed to that timeout. Concurrent SSH transport support is outside this unified runtime migration milestone.
- Revised acceptance separates actual sequential SSH session cleanup from live cross-owner kernel authorization. Existing Redirect::Store host tests cover live owner isolation. A direct Foreground execution ownership test remains required for authorized foreign owners, stale handles and release isolation. No production SSH scheduling or authorization policies are relaxed.

- Foreground ownership host acceptance 3/3 PASS, linking the actual production foreground_execution.cpp with simulated capability provisioning. Two simultaneously authorized owners cannot inspect, cancel or release each other's execution handles. Unauthorized callers, malformed requests, nonexistent handles, monotonic identities, per-owner quotas and global capacity verified.
- Final dedicated Headless BIOS security acceptance PASS in 122.3s. Single/two/three-stage fault rollback preserves committed file contents. Collected job handles are rejected by the original session. Subsequent authenticated sessions cannot access previous session temporary files. Existing cancellation, disconnect and exact process/memory reclamation assertions passed.
- Milestone 11 complete within the current single-connection SSH architecture. Live cross-owner authorization is verified at the kernel host-test boundary; sequential session cleanup and ordinary Ring3 permission denial are verified in QEMU. Concurrent authenticated SSH connections have not been implemented or accepted. Unified runtime migration progress: 11/12.

### Milestone 12: final production build and end-to-end acceptance

- Previous production kernel and public hybrid ISO preserved under build/unified-runtime/final/previous-production with verified SHA256 values. Existing private SSH deployment image remains untouched.
- Native AMD64 ABI and executable-format documentation synchronized with Manifest V2, StartupContext V1, standard descriptors and execution management syscalls 71-79. Historical i386 documentation clearly identified.
- Official build.bat all64 completed successfully in 38.6s. Production application packaging retains its explicit nine-application list; StartupProbe, StdioProbe and DualModeProbe remain independent acceptance payloads.

- Official build.bat grubiso PASS in 110.2s. New public hybrid ISO size: 59,762,688 bytes, with Multiboot2, BIOS and UEFI El Torito entries and appended GPT EFI system partition. Final kernel SHA256: 2C861BB2CA601B264622670EDAC59B90AA3CD27EEA016B9B2251350CB248CCB3. Public hybrid ISO SHA256: 2092EE225D20EF7142731AEF4176FA83876955F950BF5B926BE42C6A0085F138. Historical yuanxiangos.iso is not the newly built hybrid deliverable. Actual final firmware boot and application regression remain pending.

- Independent xorriso inspection of the final public hybrid ISO: exactly nine production application files present (ColorDemo, Counter, CounterUser, HTTPService, LogViewer, SSHService, ShellWorker, Terminal and UserProbe). No StartupProbe, StdioProbe or DualModeProbe payloads. The /boot directory contains only apps, grub and kernel.bin; no private SSH configuration directory. Production payload isolation PASS.

- Final production runtime matrix: BIOS 4/4 PASS (62.1s), x64 UEFI 4/4 PASS (69.2s). Desktop and Headless both passed with and without networking. BIOS network uses E1000; UEFI network uses modern VirtIO-net. Desktop image is byte-identical to the final public hybrid ISO; Headless image uses identical kernel and application payloads with only the default GRUB menu changed. Cumulative runtime matrix: 8/12 PASS.

- Final production runtime matrix completed: IA32 UEFI 4/4 PASS (69.8s). Cumulative 12/12 PASS across BIOS, x64 UEFI and IA32 UEFI, Desktop and Headless, with and without networking. Total test execution time 201.1s. Final production hybrid ISO hash preserved throughout the matrix. Remaining gate: final production-payload SSH acceptance and release documentation closure.

- Final production-payload SSH acceptance: Desktop and Headless BIOS 2/2 PASS (56.4s); Desktop and Headless x64 UEFI 2/2 PASS (210.0s). All images contained exactly nine production applications. Authorized authentication, strict host identity, rejected keys/users, interactive PTY, shared ShellSession, remote service management denial and session recovery passed. Cumulative final SSH acceptance 4/6; IA32 UEFI remains pending.

- Final production-payload SSH acceptance completed: Desktop and Headless IA32 UEFI 2/2 PASS (189.7s). Cumulative SSH matrix 6/6 PASS in 456.1s across BIOS, x64 UEFI and IA32 UEFI.
- Final artifact integrity PASS: newly built production kernel and public hybrid ISO retain their recorded SHA256 values. The existing user private SSH deployment ISO remains byte-identical to its pre-migration baseline. All disposable SSH deployment directories created by acceptance tests were reclaimed.

## Final unified application runtime migration acceptance

Status: COMPLETE (12/12 milestones).

- Native AMD64 application runtime with BIOS, x64 UEFI and IA32 UEFI boot compatibility.
- Manifest V2, unified application registry, explicit GUI/CLI/DualMode execution policies and StartupContext V1.
- Standard streams, bounded foreground and background execution, two/three-stage pipelines, transactional temporary-file redirection, cancellation and process reclamation.
- Public SDK startup and stream helpers, independently compiled reference applications and updated developer documentation.
- Security acceptance includes ordinary Ring3 permission denial, foreign-owner execution handle rejection, invalid argument and pointer rejection, fault rollback and session cleanup.
- Final production runtime matrix: 12/12 PASS.
- Final production SSH matrix: 6/6 PASS.
- Milestone 9 extended CLI and pipeline SSH matrix: 6/6 PASS.
- Unified SDK host acceptance: 6/6 PASS.
- Foreground ownership host acceptance: 3/3 PASS.
- Official all64 and grubiso builds: PASS.

Final public deliverables:
- build/x86_64/kernel.bin
- build/x86_64/yuanxiangos-hybrid.iso (59,762,688 bytes)
- Kernel SHA256: 2C861BB2CA601B264622670EDAC59B90AA3CD27EEA016B9B2251350CB248CCB3
- Hybrid ISO SHA256: 2092EE225D20EF7142731AEF4176FA83876955F950BF5B926BE42C6A0085F138

Acceptance evidence: build/unified-runtime/final and the independently retained milestone acceptance directories. Previous public production artifacts are preserved under build/unified-runtime/final/previous-production.

Scope limitations: physical LattePanda hardware and VirtualBox validation are not established by these QEMU results. Concurrent authenticated SSH connections remain unsupported by the current sequential SSH service. The bounded temporary-file facility is not a general persistent writable filesystem. Reference and diagnostic applications are excluded from automatic production packaging. The existing private deployment ISO was intentionally preserved; rebuilding it with build.bat sshhybridiso is a separate deployment operation using the existing authorized configuration. Private images contain host key material and must never be distributed or committed. This acceptance is not comprehensive production security certification.

### SSH management and YuanxiangOS integration

- Added deployment-specific SSH management policies: off, inspect and on. Remote ShellWorker capabilities are assigned before execution; ordinary child applications receive no management authority. HTTP lifecycle control is available under on; SSH and other critical services remain protected.
- Shared ShellSession now dispatches logs. Remote help distinguishes an empty CLI catalog from a catalog access failure. Production applications remain separate from diagnostic probes.
- Production SSH username is yuanxiang; protocol identification is SSH-2.0-YuanxiangOS_1.0. Existing key material and configuration ABI are unchanged.
- Isolated AMD64 kernel and application builds succeeded. Python syntax checks and C++17 management policy static assertions passed.
- QEMU acceptance: BIOS Desktop and Headless with off, inspect and on (six cases); BIOS Desktop and Headless with additional CLI applications (two cases); UEFI x64 Desktop and Headless with on plus CLI applications and off with production applications (four cases). All twelve cases passed.
- Verified CLI catalog enumeration, DualMode execution by command, alias and explicit executable path, exit status propagation, strict host identity, rejected unauthorized credentials, PTY operation and protected service isolation.
- Original production kernel, public and private hybrid ISO, and sixteen existing application binaries retained identical SHA256 values following isolated runtime acceptance.
- Acceptance artifacts are under build/ssh-management-acceptance. The new provisioned private image is build/ssh-deployment/test/yuanxiang-hybrid-private.iso. No acceptance probes are included in this deployment image.
