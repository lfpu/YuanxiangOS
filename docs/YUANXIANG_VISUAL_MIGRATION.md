# YuanxiangOS 1.0 Taichu - Visual Migration

## Architecture protection contract

The existing L0-L6 architecture is authoritative and must remain unchanged. This migration is limited to product presentation metadata, visible branding, logo assets, boot presentation and desktop appearance. No changes to hardware initialization, drivers, scheduler, memory management, syscall ABI, application interfaces, service semantics, network protocols or authorization policies are permitted.

## Phase A - Read-only audit

Completed. Existing source, design v0.4, runtime acceptance and production artifact hashes inspected. No source changes during the audit.

## Phase B and C1 - Initial implementation

- Added shared product presentation metadata in sdk/include/yuanxiangos/system_brand.h: YuanxiangOS 1.0 Taichu.
- Updated desktop branding, About, Terminal and SSH welcome text, shell version output, GRUB menu labels and corresponding visible-label test expectation.
- Preserved internal YuanxiangOS identifiers, yuanxiangos prompts, boot parameters, SSH identification, application IDs and ABI versions.
- Converted the original v0.4 transparent Jade Bi preview assets into three 128x128 ARGB resources using a host-only generator. No runtime image decoder or new library dependency.
- Replaced only the existing logo drawing and static boot presentation functions in kernel/vga.cpp. The Jade disc, Ink Night background and exact English slogan are now used by the static boot presentation.

### Initial validation

- Isolated AMD64 kernel and trusted application build: PASS, 37.3 seconds.
- Existing Multiboot2 validation: PASS.
- Independent AMD64 ELF64 ET_EXEC validation: PASS.
- Production artifact SHA256 comparison: PASS, 4/4 unchanged.
- Native QEMU visual acceptance: NOT RUN.
- SSH runtime acceptance: NOT RUN.

### Protected artifact baseline

| Artifact | SHA256 |
|---|---|
| build/x86_64/kernel.bin | 2C861BB2CA601B264622670EDAC59B90AA3CD27EEA016B9B2251350CB248CCB3 |
| build/x86_64/yuanxiangos.iso | FAABFB6914C32BA05A5E4C708A1C56F52BB7FE91D667647677526B3E2491E772 |
| build/x86_64/yuanxiangos-hybrid.iso | 2092EE225D20EF7142731AEF4176FA83876955F950BF5B926BE42C6A0085F138 |
| build/toolchain/efi.img | 16FE4943FE2DE16477A5312D84ECA689D16625D0A1DF0FD9B422034FF4A6867D |

## Phase C2 - Boot animation feasibility boundary

The current boot path performs one static logo presentation before synchronous platform and subsystem initialization. GUI presentation callbacks become available only in the ordinary Runtime loop, after initialization and after service polling starts. A complete early-boot animation cannot be guaranteed by that callback alone. No artificial delays, busy-wait animations, timer interrupt rendering, scheduler changes or delayed service startup are authorized. Preserve the static boot fallback rather than misrepresent a post-initialization animation as a true boot progress sequence. Full early-boot animation remains blocked unless it can be achieved within an existing non-blocking presentation path. Existing serial diagnostics remain authoritative.

All remaining runtime and visual acceptance must be demonstrated independently. Historical runtime PASS results are reference baselines, not acceptance of the new visual build.

- Isolated SSHService build: PASS, 5.1 seconds. Existing cryptographic implementation, authentication and wire protocol unchanged.

### Initial native runtime acceptance

- Isolated hybrid ISO packaging: PASS in 107.6 seconds, exactly nine production applications verified.
- Desktop BIOS without networking: PASS.
- Desktop BIOS with networking: PASS.
- Combined Desktop BIOS acceptance: 32.6 seconds using existing runtime assertions.
- Five unchanged production applications reused byte-for-byte for backward compatibility testing.
- Boot appearance screenshot acceptance remains NOT RUN.

## Phase D/E - Native visual implementation

- Added Rice Paper and Ink Night palettes using existing palette indices and v0.4 design colors.
- Converted both original Song-inspired wallpaper assets to bounded 480x300 RGB resources (1,152,000 bytes total).
- Integrated theme-aware window, launcher, Dock, Files and desktop rendering. Desktop context menu exposes the alternate theme. Theme state is session-local.
- Preserved original WindowManager geometry, client sizes, Dock placement, application ownership and input routing, except for the presentation-only brand button and theme menu.
- Existing static wallpaper cache remains unchanged. Other-theme rendering uses clipped image drawing without allocating another framebuffer cache.
- Initial independent GUI compilation: PASS, 20.6 seconds. Existing LogViewer icon RGB-to-palette conversion warnings identified and corrected; final recompilation pending.
- Dynamic wallpaper and expanded v0.4 desktop layout remain subject to presentation-only feasibility and runtime acceptance.

- Theme and wallpaper incremental build: PASS, 23.2 seconds. Existing RGB-to-palette conversion warnings corrected. No new compilation errors. Original unused len helper warning remains.
- Independent Headless GRUB configuration syntax validation: PASS. Production boot configuration and machine-readable parameters remain unchanged.

### Updated visual build runtime acceptance

- Desktop hybrid ISO packaging: PASS in 110.8 seconds, exactly nine applications.
- Headless hybrid ISO packaging: PASS in 112.0 seconds, exactly nine applications.
- Ordinary BIOS runtime matrix: 4/4 PASS in 54.9 seconds (Desktop/Headless with and without networking).
- Files interactive acceptance: FAIL in 39.1 seconds. Missing required runtime-probe background execution marker before GUI interaction. Evidence: build/yuanxiang-v1/files-input-_x6mw9b9/serial.log. Investigate fixture prerequisites before attributing this failure to the visual implementation. No assertion relaxation authorized.

- x64 UEFI ordinary runtime matrix: 4/4 PASS in 61.2 seconds. Cumulative ordinary runtime matrix: 8/12 PASS.
- Files failure investigation confirmed that the guest reached READY DESKTOP, registered all four GUI applications and passed existing Ring3, TTY, manifest and authorization checks. The ordinary image does not request yuanxiangos.runtime_probe=1, which the existing Files fixture explicitly requires. The failed invocation is retained as evidence. Rebuild a dedicated fixture image without changing production boot parameters or test assertions.

- Dedicated GUI fixture ISO packaging: PASS in 100.8 seconds, nine production applications, existing RuntimeProbe explicitly authorized only in the test configuration.
- Files interactive regression: PASS in 66.5 seconds. All four desktop applications, trusted capabilities, single-instance activation, non-desktop rejection and resource reclamation passed. Evidence: build/yuanxiang-v1/gui-acceptance/files-input-vfepjxe9. This successful run supersedes the earlier missing-fixture-prerequisite failure.
- IA32 UEFI ordinary runtime matrix: 4/4 PASS in 61.6 seconds.
- Final ordinary runtime matrix for the current visual build: 12/12 PASS across BIOS, x64 UEFI and IA32 UEFI, Desktop and Headless, with and without networking. Combined execution time: 177.7 seconds.

### Native screenshot review

- Actual QEMU Desktop, Files and Terminal screenshots reviewed at 1920x1080. Rice Paper palette, Song-inspired wallpaper, Jade Bi marks and YuanxiangOS branding are visible.
- Terminal correctly displays Welcome to YuanxiangOS 1.0 Taichu and retains the compatible yuanxiangos prompt.
- Existing application windows and bottom Dock remain functional. The current layout is intentionally retained to protect established application behavior; it is not the complete v0.4 left-Dock layout.
- Ink Night interaction and early static boot screenshots still require dedicated acceptance.

- Initial branded SSH runtime acceptance: FAIL in 49.9 seconds at the existing authorized SSH result check. Disposable private ISO packaging passed with nine applications. The reported error contained empty stderr; the root cause has not yet been established. Inspect the actual result condition and serial evidence before altering any code. SSH authentication, transport, authorization and protocol changes remain prohibited.

- SSH failure investigation identified obsolete brand-dependent assertions: the existing test requires YuanxiangOS in version output and YuanxiangOS AMD64 in interactive output. Serial evidence confirms SSH listener startup and repeated completed sessions. The command_session.cpp diff contains presentation text changes only. The test now accepts an explicitly configured expected version, preserving exit-status, authentication, identity, permissions and session-recovery assertions. Original failure evidence retained. Retest required.
- HTTP BIOS functional regression: 2/2 PASS in 65.6 seconds, Desktop and Headless. Verified GET/HEAD, fragmented requests, malformed requests, timeout, management isolation and repeated connections. HTTP protocol and response content unchanged.

- Branded BIOS SSH acceptance: 2/2 PASS in 60.1 seconds after correcting the obsolete version expectation. Verified explicit YuanxiangOS 1.0 Taichu (AMD64) output, authorized authentication, strict host identity, rejected keys/users, remote management denial, interactive PTY and session recovery. No SSH implementation changes were required to resolve the test failure.

- Native dual-theme interaction: PASS in 27.0 seconds. Real pointer input switched Rice Paper to Ink Night and back, with exact wallpaper-region pixel restoration. Evidence: build/yuanxiang-v1/visual-lz5ec88v.
- x64 UEFI SSH acceptance: 2/2 PASS in 284.8 seconds.
- IA32 UEFI SSH acceptance: 2/2 PASS in 280.4 seconds.
- Final ordinary SSH matrix: 6/6 PASS across all three firmware types and both runtime modes. Combined execution time including disposable private ISO packaging: 625.3 seconds.
- Protected production kernel, BIOS ISO, hybrid ISO and EFI image: SHA256 comparison 4/4 PASS after all current runtime and SSH tests.

- Native Ink Night screenshot reviewed: dark ink-green palette, celadon Jade Bi, Song-inspired wallpaper and matching Dock are visible. Both native themes have now been visually reviewed.
- Embedded README, ABOUT and LICENSE documents retain historical YuanxiangOS content intentionally. Their byte contents are used by existing filesystem and redirection acceptance tests; this migration does not alter embedded filesystem payload contracts or licensing statements.

### Reproducible delivery baseline

- Explicit SSH --expected-version parameter acceptance: PASS, Headless BIOS, 30.3 seconds.
- New and modified Python tools syntax validation: PASS.
- Desktop ISO: build/yuanxiang-v1/desktop.iso, 61,110,272 bytes, SHA256 36B8E8B5872E57AC305542D9B31AE202010458B6895433C360C4B38BCDB5A829.
- Headless ISO: build/yuanxiang-v1/headless.iso, 61,110,272 bytes, SHA256 2A647B99DDC689D2A85577C2B0D25C71684604C80873B6B7C0C4CF1E1B42024A.
- Existing TLS acceptance artifacts are historical and do not establish acceptance of the current visual build. Fresh isolated TLS regression remains NOT RUN.

- Actual static Jade Bi boot frame capture and normal Desktop handoff: PASS in 9.6 seconds. Evidence: build/yuanxiang-v1/boot-visual-o_efmuf6/jade-boot.png. No guest pause, artificial delay or startup scheduling modification was used.

### Architecture protection acceptance

- Actual static boot screenshot visually reviewed: complete celadon Jade Bi, central circular opening, Ink Night background and exact English slogan. Static presentation accepted; animation remains unimplemented.
- Protected architecture Git comparison against HEAD 421a03b: PASS. Kernel entry, boot/platform, hardware drivers, scheduler, memory, process management, runtime, networking, storage, filesystem, system services, WindowManager, ApplicationManager, linker and protected ABI headers unchanged.
- VGA source diff reviewed: only brand asset includes, draw_logo and show_boot_logo presentation functions changed.
- Accepted isolated kernel SHA256: C60A8E74912AF9A7BB2BB3C3F37BCCD1887F1156DBE9B5F09CA3CEE165D1085E.

### TLS regression investigation

- Current-source isolated TLS kernel compilation: PASS, 29.5 seconds.
- Dedicated TLS fixture ISO packaging: PASS, 6.5 seconds.
- TLS Desktop entropy-available runtime: FAIL, manifest rejected, 2.4 seconds.
- Remaining TLS scenarios: NOT RUN.
- The fixture reused an existing TLSProbe.gapp from before the unified Manifest V2 migration. Its actual manifest version and compatibility must be inspected before concluding that this is a visual regression. Do not relax manifest validation, change the loader or change authorization policies.

- TLS failure root cause investigation: readelf confirms the existing TLSProbe.gapp has no .yuanxiangos.manifest section. Current probe.cpp already declares YUANXIANGOS_SUPERVISED_MANIFEST(210, "TLS Probe", Diagnostic, DiagnosticMode), compatible with Manifest V2. Rebuild the existing diagnostic application using its original build target before retesting. No source change to the TLS implementation or protected runtime is required.
- Final artifact comparison after failed TLS invocation: all four protected production artifacts and both accepted Yuanxiang ISO hashes unchanged (6/6 PASS).

### TLS regression resolved

- Existing TLSProbe rebuilt successfully in 5.7 seconds without source modifications.
- ELF manifest verified: GAPP magic, Manifest V2, structure size 320 bytes, ABI 0x00040000, application ID 210, Diagnostic type, DiagnosticMode and SupervisorOnly policy.
- Dedicated TLS ISO repackaging: PASS, 6.6 seconds.
- TLS runtime matrix: 4/4 PASS in 7.0 seconds, covering Desktop and Headless with available and unavailable entropy.
- Earlier manifest rejection was caused by a stale diagnostic executable, not the Yuanxiang visual implementation. No loader, TLS, security or runtime source changes were necessary.

## Current acceptance summary

Status: CORE BRAND AND STATIC VISUAL MIGRATION ACCEPTED; FULL V0.4 MOTION AND EXTENDED DESKTOP DESIGN NOT COMPLETE.

- AMD64 kernel compilation and ELF64/Multiboot2 validation: PASS.
- Desktop and Headless Hybrid ISO packaging: PASS, nine production applications each.
- Ordinary runtime matrix: 12/12 PASS.
- SSH runtime matrix: 6/6 PASS.
- HTTP functional regression: 2/2 PASS.
- Isolated TLS runtime matrix: 4/4 PASS.
- Files interactive application regression: PASS.
- Rice Paper and Ink Night native theme switching: PASS.
- Actual static Jade Bi boot and Desktop handoff: PASS.
- Protected architecture source comparison: PASS.
- Original production artifact integrity: PASS.

### Remaining design limitations

- Complete Jade Awakening early boot animation and graphical event-driven boot status: NOT IMPLEMENTED. Existing architecture has no suitable early non-blocking presentation callback. Static logo and existing real serial diagnostics retained.
- Dynamic wallpaper, automatic low-power and high-load motion control: NOT IMPLEMENTED. Both static wallpaper themes are accepted.
- Full left-Dock layout, separate System Settings, System Overview and notification center: NOT IMPLEMENTED. Existing functional desktop geometry and application management retained.
- Physical hardware, VirtualBox and arbitrary Ring0 GUI fault isolation: NOT RUN.
- Existing auxiliary historical test fixtures still contain legacy brand expectations outside the completed ordinary runtime acceptance scope.

The user explicitly requires preservation of the existing L0-L6 architecture. Do not introduce architectural changes merely to complete decorative animation requirements. The accepted development images remain isolated under build/yuanxiang-v1. Original production images have not been replaced. Public distribution remains subject to the independent release authorization process.

## Early Boot Presentation Extension

The user authorizes a narrowly scoped early non-blocking Boot presentation entry. All other L0-L6 architecture remains protected.

Boot timing audit:
- IDT interrupts are enabled only after service registry initialization and ClockSource configuration.
- Existing PIT interrupt ticks therefore cannot provide continuously advancing time during the earliest initialization stages.
- Do not move interrupt enablement, reconfigure timers, start auxiliary CPUs, introduce scheduler tasks or modify service initialization order for decorative animation.
- Investigate a presentation-local read-only hardware time reference where its frequency can be established reliably. Otherwise retain a safe static fallback until an existing monotonic source becomes available.
- Presentation updates must be cooperative, bounded, frame-rate limited and invoked only from existing boot execution context. No animation work in interrupt handlers. No deliberate boot delay.
- Status messages must reflect actual completed initialization steps or observed failures. Network device registration must not be represented as DHCP completion or network readiness.
- Stop presentation immediately at the existing Desktop initialization boundary. Animation completion is never a readiness condition.
- Fast boots may legitimately skip animation phases. Full animation playback must be tested independently of production boot duration.
- Headless must not initialize or access any graphical presentation resources.
- All seven previously accepted artifact hashes were verified unchanged before starting this extension. Four reportedly deleted network source files remain present; no network source restoration or modification is required.

### Boot presentation integration build correction

The first isolated kernel build failed because the new presentation header used an SDK-relative include name, while the existing kernel compilation does not add sdk/include to its include search path. Corrected only the include directive in boot_presentation.h to the existing repository-relative SDK header location. No Makefile, SDK public interface, compiler configuration or architectural changes were required.

### Early Boot implementation checkpoint

- Added jade_awakening_motion.h: pure integer animation timeline and fixed-point rotation.
- Added boot_presentation_clock.h: read-only invariant TSC timing when CPUID supplies a valid crystal ratio; no timer ownership or interrupt configuration changes.
- Added boot_presentation.h: cooperative framebuffer renderer with frame-rate limiting, observed initialization status, error freeze and static fallback.
- Added narrow presentation-only hooks to kernel/kernel.cpp. Original initialization order, fatal paths, IRQ enablement and runtime handoff remain unchanged.
- Independent AMD64 kernel build: PASS (36 seconds on incremental retry).
- ELF64 executable and Multiboot2 validation: PASS.
- Native animation playback and system regression: NOT RUN at this checkpoint.
- Important limitation: unsupported early TSC frequency reporting currently selects static presentation. Native full-motion acceptance requires verification on a trustworthy early time source; host timeline tests alone do not establish that production boot displays the complete sequence.

### Host motion and packaging checkpoint

All eight host motion test groups passed. Maximum absolute fixed-point sine approximation error across 1024 angular samples: 0.00162886. Six reused production applications passed source/destination SHA256 comparison; three trusted applications were rebuilt in isolation.

Desktop Hybrid ISO packaging and verification: PASS, nine applications and both EFI executables verified. The combined Desktop/Headless packaging command exceeded its 180-second timeout during the second ISO build. This is a packaging execution timeout, not evidence of a kernel or boot-animation failure. Retry Headless independently with a larger timeout and retain the accepted Desktop image.

Do not infer native animation success from host mathematics or ISO packaging. Actual early clock selection, framebuffer motion, immediate handoff and runtime regression require separate QEMU evidence.

### Native boot observation checkpoint

- Desktop and Headless Hybrid ISO packaging: PASS; both images are 61,118,464 bytes and contain nine verified applications.
- Desktop and Headless BIOS without networking: 2/2 PASS.
- Native QEMU frame capture: Desktop handoff PASS; Jade Bi rising animation NOT DEMONSTRATED.
- New image observed framebuffer-ready to runtime-ready interval: 4594 ms. Previous static image: 4734 ms. Single-run host observations are not sufficient to establish a performance improvement or prove absence of rendering overhead.
- Both images yielded two candidate boot frames. The initial capture algorithm incorrectly considered any black-to-static background transition evidence of fading. Tightened the criterion to require at least two intermediate background colors.
- Continue early clock investigation and native rendering acceptance. Do not mark the animation complete based on successful compilation, static fallback, or host timeline mathematics.

Evidence directories: build/yuanxiang-boot-animation/boot-motion-3apy_4t3 and boot-motion-5vgebem7.

### Early clock root cause confirmed

Native QEMU BIOS evidence reports INVARIANT TSC NOT REPORTED, ACPI ROOT UNAVAILABLE and HPET PIT CLOCK RETAINED. The new presenter therefore correctly selected static fallback rather than assuming an unsupported early time source. Captured frames show black followed by a fully visible stationary Jade Bi, with no demonstrated intermediate rising frames.

This is an unresolved functional limitation, not successful animation acceptance. Continue investigating an isolated presentation timing method and safe cooperative rendering opportunities. Preserve all existing interrupt, scheduler, ACPI validation, memory management and runtime contracts. Do not bypass hardware validation or add artificial boot waits to manufacture a passing animation test.

### Revised early timing investigation

Memory initialization contains an existing verified Ring3 process self-test that requires Platform::Clock ticks to advance. Therefore, the earlier assumption that PIT interrupt time cannot advance anywhere before the final IDT::enable_interrupts call is incomplete. Audit the existing interrupt-state transitions and reuse existing verified timing opportunities where possible.

PIT channel 0 is configured at 100 Hz and remains reserved to the existing platform clock. Its latched hardware count cannot establish elapsed time across arbitrarily long sampling gaps. Do not reprogram channel 0, claim channel 2, enable the speaker, or introduce calibration waits merely to animate the splash. BIOS ACPI validation remains unchanged. Prefer existing clock progression and narrow cooperative Boot presentation checkpoints over introducing new hardware ownership.

### Early lifecycle and existing-clock continuation

The presenter now begins immediately after successful VGA initialization, before Memory initialization. It consumes actual existing PIT ticks when available and preserves its elapsed epoch across the ordinary ClockSource transition. No PIT programming, IRQ enablement, scheduler, memory initialization or service ordering was changed.

Independent kernel build and Multiboot2 validation: PASS. desktop-early.iso packaging with nine applications: PASS. Actual QEMU Desktop handoff: PASS. Three candidate boot frames were captured, but graded background fade and Jade Bi rising criteria both remain unfulfilled. The observed framebuffer-ready to runtime-ready interval was 5063 ms; this isolated observation is not a performance acceptance result.

Next: obtain quantitative presenter timestamps and frame counts; determine whether additional safe cooperative presentation opportunities exist. If the existing boot sequence finishes before an animation phase, handoff remains immediate. Do not wait for visual completion.

### Sparse presentation checkpoint diagnosis

The third native frame capture shows black at host-observed 109 ms, a fully visible Jade Bi at 4813 ms, and another fully visible frame at 4938 ms. No intermediate background shades were captured and the two visible Jade Bi centroid positions differ by only 1.73 pixels. Therefore, the required rise and fade remain unverified.

The existing PIT time source now advances during actual Ring3 boot tests, but the cooperative presenter has no invocation opportunity inside long synchronous initialization operations. This is separate from the earlier TSC capability limitation. Add bounded presentation-only handoff diagnostics to quantify actual elapsed guest time and rendered frame count. Preserve the original L0-L6 architecture and all scheduler, memory, driver and runtime semantics.

### Cooperative boot checkpoint acceptance

- Nine observational checkpoints added within the existing process boot self-test, plus two around its invocation in memory initialization. No scheduler algorithm, process operation, resource ownership, public interface or existing assertion was changed.
- AMD64 kernel compilation and Multiboot2 validation: PASS.
- Desktop cooperative Hybrid ISO packaging: PASS.
- Existing process FPU isolation and FIFO capacity/generation/retirement checks: PASS.
- Desktop runtime handoff: PASS.
- Native presenter rendered four frames before handoff. Guest elapsed presentation time was 3540 ms (0xdd4), without invariant TSC. Last Jade opacity was 255 and last slogan opacity was 105. The animation correctly stopped before the 4000 ms rotation phase because the existing boot sequence completed earlier.
- Host-observed framebuffer-ready to runtime-ready interval: 4687 ms, versus 4734 ms in the earlier single-run static baseline. Performance equivalence is not yet established statistically.
- Native graded background fade and Jade rise: FAIL to demonstrate. The earliest captured visible Jade frame was at 4391 ms host-observed time. Existing interrupt-derived time and sparse presentation opportunities still skip the early phases.

Evidence: build/yuanxiang-boot-animation/boot-motion-p49er1j1.

### Cooperative implementation runtime regression

All twelve existing runtime acceptance cases passed using the same cooperative Boot kernel:
- BIOS: Desktop/Headless with networking enabled and disabled, 4/4 PASS.
- x64 UEFI: Desktop/Headless with networking enabled and disabled, 4/4 PASS.
- IA32 UEFI: Desktop/Headless with networking enabled and disabled, 4/4 PASS.
- Headless graphical initialization and Boot presentation exclusion: 6/6 PASS.
- All six Desktop cases rendered four native presentation frames. Guest presentation elapsed time ranged from 3430 to 3490 ms. All reached full Jade opacity and partial slogan opacity before immediate handoff. No case reached the 4000 ms rotation threshold.

This establishes compatibility of the cooperative implementation, but not full native animation fidelity. The remaining early-phase problem is insufficient presentation opportunities and elapsed hardware tick progression between those opportunities. Do not change scheduler quanta, enable interrupts earlier, or introduce artificial boot delays.

### Quantitative frame-history diagnosis

Motion-v2 rendered four frames across 90 cooperative checkpoint invocations. Actual guest frame timestamps were 0, 70, 3410 and 3520 ms; handoff occurred at 3530 ms. The interval between the second and third rendered frames was 3340 ms. The available checkpoints therefore do not yet explain the exact source of the skipped animation interval. Last slogan opacity was 102; rotation was correctly skipped because readiness preceded 4000 ms.

Do not add further process self-test checkpoints blindly. First identify which existing boot operation advances presentation time across this interval. Evidence: build/yuanxiang-boot-animation/boot-motion-1se2j3_i.

### Main animation gap localized

The largest measured cooperative checkpoint gap begins at guest time 270 ms, immediately after Application discovery completed, and lasts 3080 ms. The next checkpoint occurs at 3350 ms. This localizes the missing background fade and Jade rise to the existing run_user_probe_test() operation, rather than the earlier Manager::self_test() operation.

The correct next step is to add optional presentation observation points inside the existing user probe dispatch loops, only after dispatch returns to the original supervisor context. Preserve every test assertion, dispatch count, timeout, resource cleanup operation and return condition. No artificial waits or additional dispatch operations are authorized.

Evidence: build/yuanxiang-boot-animation/boot-motion-2brysfqe.

### Exact remaining animation gap identified

Motion-v3 rendered eight frames across 105 checkpoints. The largest gap is now precisely localized to TimerWaitProbe::run(): start 490 ms, duration 2830 ms, next sample 3320 ms. Existing timer-wait correctness and resource-reclamation tests passed. This existing repeated deadline/cancellation test provides the required cooperative presentation opportunity without introducing any additional work or artificial delay.

The next modification is limited to one optional presentation observation after each successful existing timer-wait scenario. No changes to timer deadlines, wait semantics, scheduler, interrupt delivery, test repetition count or assertions.

Evidence: build/yuanxiang-boot-animation/boot-motion-7b8_j3mn.

### Native Jade Awakening animation breakthrough

Motion-v4 successfully demonstrated the requested rising intact Jade Bi animation on the actual native framebuffer, without modifying the existing boot workload or introducing artificial waiting.

- Native background gradient fade: PASS.
- Intact Jade Bi upward motion and opacity increase: PASS.
- Jade Bi settles at its final position: PASS.
- Native slogan fade begins after the stillness phase: PASS, multiple increasing opacity samples recorded.
- Actual Desktop handoff: PASS.
- Existing TimerWait deadline/cancellation/reclamation and UserELF execution tests: PASS.
- Rendered frames: 33; independently captured distinct candidate framebuffer frames: 24; cooperative checkpoint invocations: 137.
- Largest checkpoint gap reduced from 2830 ms to 210 ms.
- Guest presentation ended at 3660 ms. Last slogan opacity was 143/255. Full slogan reveal and native rotation were preempted by actual boot completion, as required by the no-minimum-duration contract.
- Captured Jade centroid moved from approximately 191 to 128 pixels within the inspected region, while peak green intensity increased from 33 to 191.
- Host-observed framebuffer-ready to runtime-ready time: 4953 ms. A single observation does not establish performance equivalence.

Evidence: build/yuanxiang-boot-animation/boot-motion-yv5yjr97.

Native slow rotation remains NOT RUN because the normal startup path completed before its 4000 ms threshold. Its 30-second clockwise timeline and fixed-point arithmetic were separately verified by host tests. Do not delay production boot to display this phase.

### Final motion-v4 runtime and performance acceptance

- BIOS Desktop/Headless with networking enabled and disabled: 4/4 PASS.
- x64 UEFI Desktop/Headless with networking enabled and disabled: 4/4 PASS.
- IA32 UEFI Desktop/Headless with networking enabled and disabled: 4/4 PASS.
- Headless graphical isolation: 6/6 PASS.
- Desktop native presentation: all six runtime configurations rendered 32 or 33 frames across 137 cooperative checkpoints.
- BIOS authenticated SSH Desktop/Headless: PASS, including existing identity, command execution, PTY, denied access and recovery checks.
- HTTP Desktop/Headless: 2/2 PASS, including fragmentation, GET/HEAD, error responses, timeout, management isolation and repeated connections.
- Repeated native animation verification: 3/3 PASS. Static negative control: 3/3 PASS.
- Static baseline observations: 4375, 4531, 4422 ms; median 4422 ms.
- Animated observations: 4953, 4719, 4969 ms; median 4953 ms.
- Observed median increase: 531 ms (12.01%). These measurements include QMP screenshot capture overhead; they do not isolate native rendering cost. No deliberate startup waiting was introduced, but zero performance overhead must not be claimed.

The final candidate remains frozen under build/yuanxiang-boot-animation/final-acceptance. All remaining tests must use this exact kernel and application set unless a separately identified diagnostic fixture is required.

### Final architecture and compatibility audit

- Final SSH acceptance: 6/6 PASS across Desktop and Headless under BIOS, x64 UEFI and IA32 UEFI, including VirtIO-net configurations.
- Protected artifact SHA256 verification: 7/7 PASS. Existing production kernel, production ISO images, EFI image and the previous Yuanxiang v1 candidate remain unchanged.
- Source whitespace validation: git diff --check PASS.
- Boot presentation begins immediately after validated framebuffer initialization, before memory initialization.
- The presentation uses cooperative observations of existing boot work. No new scheduler, worker thread, interrupt handler, hardware timer configuration or artificial startup delay is introduced.
- Changes in memory initialization and process code are confined to boot observation checkpoints at existing self-test boundaries. Existing assertions, resource checks, scheduling operations, system calls and application ABI remain unchanged.
- The callback is attached only for graphical boot and detached before GUI initialization.
- Native Desktop execution rendered 32-33 frames in each of six firmware/network configurations. All six Headless configurations remained outside the graphical presentation path.
- Native rotation was not reached because the existing boot sequence completed before the 4000 ms rotation phase. This is expected for immediate handoff; rotation must be verified independently without delaying production boot.

### Boot presentation final acceptance — COMPLETE

Production Presenter host framebuffer tests: 8/8 PASS, compiled with C++17, -O2, -Wall, -Wextra and -Werror.

- Actual Jade Bi texture rotation, wraparound, rise and slogan rendering: PASS.
- Immediate runtime handoff terminates presentation: PASS.
- Failure freezes the actual current frame and displays diagnostics: PASS.
- Reduced-motion static fallback: PASS.
- Indexed framebuffer static fallback: PASS.
- Headless framebuffer isolation: PASS.
- Deferred clock availability without waiting: PASS.
- Cooperative checkpoint attachment and detachment: PASS.

The host test executes the unchanged production Presenter, motion timeline and Jade Bi texture rasterizer with substituted clock, framebuffer and serial hardware boundaries.

Native QEMU background fade and intact Jade Bi ascent: PASS, repeated 3/3. Native slogan reveal: PASS, observed partial fade before handoff. Native complete slogan and rotation phase: NOT RUN because normal runtime readiness occurs before the rotation start timestamp. No artificial delay is permitted to force completion of decorative animation. Physical hardware and native invariant-TSC timing path: NOT RUN.

Final runtime compatibility matrix: 12/12 PASS. SSH: 6/6 PASS. HTTP: 2/2 PASS. Headless graphical isolation: 6/6 PASS. Protected artifact verification: 7/7 PASS. Final source diff check: PASS, with existing CRLF conversion warnings only.

The current L0-L6 architecture, scheduling algorithms, memory management mechanisms, hardware drivers, application ABI, service protocols and runtime initialization ordering remain unchanged. Existing boot and boot-only self-test boundaries contain optional presentation observations; no new execution thread, interrupt handler or timer ownership was introduced.

Final candidate artifacts are isolated under build/yuanxiang-boot-animation/final-acceptance/.

SHA256:
- kernel/kernel.bin: 95024B0B5B3E6A260C695CB146639BE67D683090FCE3DE36D5AEED9815430680
- desktop.iso: D2ABD823D47723E3598E1C4CD3FBBB897633B5EB9E182F76F18FB5DDE4109D15
- headless.iso: D82C6868DDBF262342E3AA201856AB1D2EEE023AE277D7C52A7E9CAA63D0FFD9
- applications/ColorDemo.gapp: 996C67C59F49643B76B2106DBE7F74850C87CE942218D72A858BB67445591C68
- applications/Counter.gapp: B1122F484A703CC7FF2B01A1AC097418FC3F41526BA8C04C88C8D5DC632EA75F
- applications/CounterUser.gapp: 143AD10B4BE4E4E6262C1B85414EDE2733E1F092DBA5B649827DB023DBCE1C82
- applications/HTTPService.gapp: 8EBEDB6F3484BFB9956B7ACAE0ADB79A6161885D3B3F07F2FE927390D498E870
- applications/LogViewer.gapp: A5CE271672EA5DC4D7038D7B9E2A0B250E2C7D8B8CCBEF3826E95443B479E14E
- applications/ShellWorker.gapp: B0C36E012F1A15F28671672B06515A07B4E6F2CDEAC1FAFFA43826CD62137D17
- applications/SSHService.gapp: 84823ED47FFB7739483ED09040B9CA4D270981C2B54E659D3252284704C983BA
- applications/Terminal.gapp: 8AB634C3B20511ADC20B6B3BB05C6A64C82073AE15136428B9C4F5F9A55F9A6C
- applications/UserProbe.gapp: 8967F99D6004F237FB252FC55753EE468FC8397CE51A777B018AC81D55671FF8

Boot-only implementation and scoped acceptance are complete. Physical hardware validation remains a separate follow-up. This completion does not imply full v0.4 desktop migration or public release authorization. No production artifact promotion, Git commit or public distribution has been performed.

### Desktop refinement: native wallpaper acceptance

- Static wallpaper resources restored from 480x300 to original 1440x900, with bilinear sampling and aspect-preserving cover.
- Four independently generated antialiased masks preserve the Song landscape composition. Mountains and river move independently; bamboo remains stationary.
- Host sampling and motion-policy tests: PASS. Optimized scanline comparisons: 5675474 exact alpha comparisons and 11584000 exact scene pixel comparisons, PASS.
- Initial native full-frame rendering exceeded the 30 ms budget, reaching 220-230 ms. Scanline optimization reduced subsequent measured peaks to 60 ms, but native motion still failed.
- Cooperative double-buffered frame generation, limited to 24 rows per update, resolved native motion acceptance without relaxing the rendering budget.
- Final native QEMU wallpaper acceptance: 6/6 PASS, including both themes, motion off, resume, low-power mode and theme switching while low-power is active.
- Final observed 1920x1080 software rendering: approximately 1-2 presented frames per second, 10-20 ms maximum composition time in the last eight measurement intervals. The configured 10 FPS limit remains a ceiling, not a measured achieved rate. Frame-generation CPU cost is separate from these compositor measurements.
- Native high-load suspension remains pending dedicated workload validation; Host policy tests passed.
- Final Desktop and Headless images packaged successfully with nine applications using the same final kernel.
- Evidence: build/yuanxiang-desktop-refinement/visual-t2ib2cp_/

### Desktop refinement: final compatibility evidence

- Final cooperative wallpaper kernel: BIOS, x64 UEFI and IA32 UEFI runtime matrix, 12/12 PASS.
- Headless graphical isolation: 6/6 PASS.
- BIOS Desktop/Headless SSH interactive prompt and security regression: PASS.
- Native HTTP Desktop/Headless regression: 2/2 PASS.
- Host Web response encoder: 6/6 PASS.
- Terminal and SSHService candidate binaries contain the new yuanxiang prompt and no legacy yuanxiangos prompt.
- All ten protected artifact SHA256 values match the desktop refinement starting baseline.
- Source diff validation: PASS. Runtime changes are limited to the read-only BSP idle-accounting accessor. Existing scheduling, interrupt delivery, networking and idle decisions remain unchanged.
- Dedicated native CPU-load test: idle motion PASS; workload launch observation unresolved. GUI registration rejection of a CLI-only executable is expected under the existing GUI registration contract and does not establish failure of the independent CLI registry. Further investigation is required before claiming native high-load suspension and recovery PASS.

Final desktop refinement candidate SHA256:
- kernel/kernel.bin: 187B2FA444FCFB78B8B69E1EDC355BA74E4868BCF8BEF936E860826A96A56B98
- desktop.iso: 8B29FD2959920E27CEB200C92AD0C82116BEEEB5C8C43BC60F4CD4D45AEDA38D
- headless.iso: 5128B714C4324CD3956B0698A4F41C2BDDE695B736348BA8F13007D97FBF6A0F
- x64 UEFI SSH Desktop/Headless with VirtIO-net: PASS.
- CPU-load fixture executable registry: 9/9 accepted, zero rejected. Existing standard-stream lifecycle checks: PASS. CLI-only rejection by the separate GUI registry is expected. The original load test incorrectly waited for a foreground completion marker during execution; the test is corrected without altering production behavior. Native high-load acceptance remains pending the corrected test result.

### Desktop refinement: final high-load acceptance

- Native QEMU idle wallpaper animation: PASS.
- Native wallpaper suspension during a continuous Ring3 CPU workload: PASS.
- Native wallpaper recovery after workload cancellation and exit status 130: PASS.
- CPU workload evidence: build/yuanxiang-desktop-refinement/load-fixture/visual-wlt4pbyb/.
- IA32 UEFI SSH Desktop/Headless with VirtIO-net: PASS. Final SSH firmware/mode matrix: 6/6 PASS.
- The disposable CPU-load fixture uses the final production kernel and an additional test-only application. It is not a distribution image.
- Wallpaper low-power mode controls decoration only; it does not change hardware power states. Automatic load protection uses measured BSP idle accounting, not whole-machine CPU utilization.
- Physical hardware power consumption, battery-state integration and remote/locked graphical session integration: NOT RUN or unavailable through current presentation interfaces.
- Native Web Management browser acceptance: NOT RUN. Host response encoder and updated page branding assertions: 6/6 PASS.
- Existing internal YuanxiangOS namespaces, SDK include paths, protocol identifiers, authentication usernames and ABI contracts remain unchanged.

All three requested desktop refinement features have passed their scoped implementation checks. Native wallpaper motion and real high-load suspension/recovery are verified. Existing L0-L6 architecture is preserved. No production artifact promotion, Git commit or public distribution was performed.

### VirtualBox low-memory boot regression

User deployment: build.bat sshhybridiso, yuanxiangos-hybrid-private.iso, VirtualBox 7.2.8, BIOS, PIIX3, one CPU, 32 MiB guest RAM and 128 MiB video RAM.

The production kernel is byte-identical to the previously accepted desktop refinement kernel. Multiboot2 header validation passes, but VirtualBox at 32 MiB fails before kernel serial output. Disposable VirtualBox tests with the exact same private ISO reproduce the failure at 32 MiB and reach Desktop readiness at both 64 and 128 MiB. The kernel file grew from 2229648 to 17353064 bytes after wallpaper resources were expanded. The physical kernel end moved from 0x00d4e000 to 0x01bcc000.

The previous acceptance matrix used 512 MiB RAM and missed this low-memory regression. Corrective direction: lossless compact wallpaper resources, unchanged image resolution and appearance, bounded resource access, existing static fallback, no linker relocation or memory-management changes. The user's existing VM configuration remains untouched. Actual 32 MiB boot recovery must be verified before closing the defect.

### User decision: retain uncompressed wallpaper resources

The user explicitly declined wallpaper resource compression and accepted increasing guest RAM. The proposed RLE implementation is cancelled before integration. Retain the original 1440x900 RGB resources, antialiased alpha masks and cooperative double-buffered renderer.

VirtualBox BIOS boot results using the exact private SSH hybrid ISO: 32 MiB FAIL before kernel entry; 64 MiB PASS to Desktop readiness; 128 MiB PASS to Desktop readiness. Recommend 128 MiB for ordinary Desktop use and 512 MiB for development and full regression testing. These are configuration recommendations, not newly enforced kernel minimums. Dynamic wallpaper remains subject to the existing memory availability and load protection policy.

No changes to linker layout, memory management, boot animation, application ABI or hardware architecture are required. The existing user VM configuration is not modified automatically.
