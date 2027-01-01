# YuanxiangOS SDK V4

## 1. Overview

YuanxiangOS supports independently compiled native AMD64 GUI, CLI and DualMode applications, as well as supervisor-managed services and reserved internal application categories. Applications are static ELF64 ET_EXEC binaries with the .xap extension, loaded into private Ring 3 address spaces. The syscall ABI is 0x00040000, the application manifest is V2 (320 bytes), and the unified startup context is V1. BIOS, x64 UEFI and IA32 UEFI are boot firmware choices, not different application architectures.

New user applications do not require kernel-side callbacks, application-specific registration code, or recompilation of the kernel. GRUB supplies binary files to the read-only /Applications directory at boot. Application discovery validates each executable and its manifest before registering its metadata. The process itself is created when the user launches the application.

## 2. SDK layout

- sdk/include/yuanxiangos/syscall.h: low-level INT 0x80 wrappers and ABI constants.
- sdk/include/yuanxiangos/gui_ipc.h: pointer-free GUI events, client information and draw commands.
- sdk/include/yuanxiangos/user_manifest.h: application metadata and declaration macro.
- sdk/include/yuanxiangos/user_gui.h: reusable Canvas, event loop, hit testing and log helpers.
- sdk/linker/user_x86_64.ld: standalone AMD64 ELF64 executable linker script.
- sdk/include/yuanxiangos/startup.h: fixed-width StartupContext V1 ABI.
- sdk/include/yuanxiangos/startup_view.h: bounded read-only access to startup arguments, environment and working directory.
- sdk/include/yuanxiangos/stdio.h: process-local standard descriptors and nonblocking stream operations.
- sdk/include/yuanxiangos/stdio_stream.h: bounded partial-transfer, EOF and timeout helpers.
- apps/stdio_probe: CLI reference and standard-stream acceptance application.
- apps/dual_mode_probe: shared executable with explicit GUI and CLI mode selection.
- sdk/build/user_app.mk: common application build rules.
- sdk/build/package_iso.py: independent application and kernel ISO packaging.
- apps/color_demo: standalone user GUI example using only SDK headers.
- apps/counter_user: migrated Counter with the original UI preserved through local user-space adapters.

The legacy application.h, app_services.h, compatibility_v1.h and module_abi.h describe trusted compatibility interfaces. They must not be interpreted as permission to invoke kernel function pointers from Ring 3.

## 3. Toolchain

Use Linux or WSL Ubuntu with native AMD64 g++, binutils, make, Python 3, grub-pc-bin, grub-efi-amd64-bin, grub-efi-ia32-bin, grub-common and xorriso. The public SDK requires AMD64 C++17 and explicitly rejects ARCH=i386. Windows QEMU is used for automated integration testing in this repository.

Build an SDK example:

```sh
make -C apps/color_demo all inspect
```

The resulting file is build/applications/x86_64/ColorDemo.xap. An explicit command-line OUT overrides the default output directory, allowing isolated application builds. The inspect target prints ELF headers, section headers, segment permissions, manifest bytes and undefined symbols. A valid standalone binary has no unresolved symbols.

## 4. Creating an application

Create a directory containing main.cpp and Makefile. A minimal Makefile is:

```makefile
SDK ?= ../../sdk
OUT ?= build
APP_NAME = Hello
SOURCES = main.cpp
include $(SDK)/build/user_app.mk
```

A minimal GUI application is:

```cpp
#include <yuanxiangos/user_gui.h>
namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    1001, U::ShowInDock | U::ShowInLauncher | U::Minimizable,
    320, 240, 280, 200, "Hello", "Hello YuanxiangOS",
    U::ApplicationType::Gui, U::GuiMode,
    U::LaunchPolicy::SingleInstance, 0, 0, 0, "hello", {}
};

static G::Canvas canvas;

static void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0xF5F5F7);
    c.text(24, 24, "Hello from Ring 3", 0x202124);
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const G::Callbacks callbacks = {nullptr, nullptr, draw};
    G::run(callbacks, canvas);
}
```

Compile with make. Choose an application ID not used by another packaged application. IDs 1 through 3 are reserved for built-in applications; the bundled Counter and Colors applications use IDs 4 and 5.

## 5. Manifest format

The fixed 320-byte Manifest V2 is stored in the .yuanxiangos.manifest ELF section. It contains the magic GAPP, manifest version, structure size, syscall ABI version, AppId, GUI flags and dimensions, name, title, application type, execution modes, launch policy, maximum argument count, canonical command and up to four aliases. Manifest V1 is rejected. Required names must be NUL-terminated printable ASCII. Non-GUI categories must not advertise window metadata. Service, Internal and Diagnostic metadata does not grant supervisor authority or capabilities.

Window dimensions must be within 152–1920 pixels wide and 112–1080 pixels high. The window manager can further clamp dimensions to the available screen work area.

Flags describe Dock visibility, Launcher visibility, minimizing, maximizing and resizable metadata. At least one launch surface is required. Interactive border resizing is not yet implemented. Duplicate AppIds, unsupported flags and incompatible ABI versions are rejected.

## 6. GUI programming

The SDK calls start once after checking CPL3 and ABI compatibility. The event callback returns true when application state changes and a redraw is needed. The draw callback receives a Canvas and current client dimensions. Coordinates are relative to the window client area, not the screen.

Canvas operations include fill_rect, draw_rect, rounded_rect, text and line. RGB colors use 0xRRGGBB. A frame contains up to 64 commands; each text command supports up to 63 ASCII characters plus the terminator. Invalid or overflowing command buffers are rejected as a whole. Stale frame generations are retried by the SDK event loop.

MouseDown, MouseUp, PointerCancel and FocusLost are important for correct button capture. Update state only after a valid press and release sequence. The Colors example demonstrates this pattern. Keep callbacks bounded so the scheduler can share CPU time among applications.

The kernel owns real windows, clipping, framebuffer access and resource handles. The application submits drawing commands through syscalls. It never receives a framebuffer pointer or supervisor callback addresses.

### Event-driven windows on x86-64

Use `YuanxiangOS::UserGUI::run()` by default for ordinary windows. The `start`, `event`, and `draw` callbacks are unchanged. Rebuild the `.xap` with the updated SDK to pick up the new event loop: it is implemented in `user_gui.h`, so updating the kernel alone does not change an already compiled application.

**Redraw only when the output changes.** Return `true` from the `event` callback when an event changes visible state, and `false` when no repaint is needed. For example, Colors redraws for a change in button or swatch state; Counter need not redraw when the pointer moves within the same button and its hover state stays the same. Let the SDK handle the initial frame and kernel draw requests, including those generated by window state changes.

**Custom loops should wait, not poll.** `UserABI::receive_event()` still returns `WouldBlock` when no event is available. Drain available events, submit a frame if needed, then call `UserABI::wait_event()` when there is no local work left. The wait returns when input or a draw request is ready; it does not consume the event. Call `receive_event()` again to read it. `yield()` only gives up the current turn and leaves the process runnable, so a tight loop that polls and yields can still saturate a vCPU.

**Periodic updates need a wakeup source.** `wait_event()` currently has no timeout. Polling `ticks()` around it does not make a clock, animation, or periodic refresh advance while the queue is empty. Use a real timer event or deadline-based wait once the SDK provides one; neither is added by this change. Do not rely on an idle spin loop for periodic updates.

**Compatibility.** `WaitEvent` is an additive x86-64 syscall; the existing syscall numbers and x86-64 ABI version (`0x00040000`) are unchanged. The updated shared loop falls back to `yield()` on an older kernel with the same ABI if it returns `NotImplemented`; the idle CPU improvement requires a kernel that implements `WaitEvent`. Existing binaries retain their original behavior until rebuilt. The obsolete i386 application runtime is no longer supported.

## 7. Independent packaging

The SDK packager accepts an existing kernel and an explicit list of application binaries. For example, run from the YuanxiangOS repository root:

```sh
python3 sdk/build/package_iso.py \
  --arch x86_64 \
  --kernel build/x86_64/kernel.bin \
  --grub bootloader/grub64.cfg \
  --output build/custom.iso \
  build/applications/x86_64/Counter.xap \
  build/applications/x86_64/UserProbe.xap \
  build/applications/x86_64/CounterUser.xap \
  build/applications/x86_64/ColorDemo.xap \
  build/applications/x86_64/Terminal.xap \
  build/applications/x86_64/LogViewer.xap
```

Append your independently compiled Hello.xap to this argument list. There is no need to modify kernel source code or manually add module statements to grub.cfg.

The packager generates explicit GRUB module statements in a fresh temporary staging directory, checks the generated configuration and verifies the extracted ISO contents byte-for-byte before replacing the requested output. It accepts at most 16 boot applications with unique case-insensitive basenames.

Counter.xap and UserProbe.xap are trusted regression fixtures, not normal third-party GUI applications. Keep the trusted fixtures unchanged when preparing development images. The legacy Counter module is executed only during the compatibility self-test; ordinary production discovery does not execute arbitrary ET_DYN modules in Ring 0.

## 8. Execution and isolation limits

- Private user address spaces with process-owned physical pages.
- Read-only executable pages and a guarded user stack.
- Native AMD64 user executable link base 0x0000008000000000. Four 4 KiB stack pages are allocated; unified startup applications also reserve space for their startup image.
- Up to 16 process slots; each process owns at most 256 image/stack pages.
- Round-robin scheduling with a nominal 100 Hz PIT and five-tick maximum quantum.
- User pointers and window ownership are checked at syscall boundaries.
- Faulted or exited processes are reaped in supervisor context.
- The current ABI is integer-only. CR0.TS prevents ordinary user floating-point/SIMD state access; floating-point context switching is not implemented.
- No POSIX libc, C++ exceptions, RTTI, general user heap allocator, dynamic linking or arbitrary window creation is provided. Networking and standard streams use explicit YuanxiangOS syscall interfaces and kernel authorization. Shell redirection provides bounded, session-owned temporary storage, not unrestricted persistent filesystem writes.
- The AMD64 ELF loader rejects writable/executable segment combinations. Hardware NX availability and enforcement depend on CPU support and the active paging policy; ELF validation alone must not be treated as a complete execution-protection guarantee.

This SDK is an educational operating-system development baseline, not a production security sandbox.

## 9. Repository build

Windows: run build.bat all64 and build.bat grubiso for the native AMD64 build and hybrid ISO. The production hybrid image is build/x86_64/yuanxiangos-hybrid.iso. Use Makefile.x86_64 for native Linux/WSL kernel builds. Private SSH deployment images contain host key material and must never be distributed or committed.

See USER_SYSCALL_ABI.md, USER_MODE_ARCHITECTURE.md and ELF_APPLICATION_FORMAT.md for lower-level implementation details.

## 10. Historical SDK acceptance results (2026-12-18)

The following results, artifact hashes, build paths and reproduction commands describe the earlier SDK baseline. They are retained as historical evidence, not as current AMD64 build instructions.

All planned V1–V4 application architecture milestones passed the automated QEMU acceptance tests on 2026-12-18.

| Test | Result |
|---|---|
| Windows WSL2 build.bat grubiso | PASS |
| Linux/WSL make iso | PASS |
| ISO binary extraction and verification | PASS |
| Memory configurations: 32, 64, 128, 256, 512 MiB | 5/5 PASS |
| PMM, kernel heap, VMM, ELF and manifest self-tests | PASS |
| Ring 3 execution and timer preemption | PASS |
| User pointer validation and GUI syscall permissions | PASS |
| CPU protection faults, illegal instructions and x87 restriction | PASS |
| Counter GUI interaction and lifecycle pixel assertions | PASS |
| Counter and Colors concurrent process state isolation | PASS |
| Dynamic Dock and Launcher startup | PASS |
| Process shutdown and physical memory reclamation | PASS |
| 1920x1080 GUI lifecycle and pixel assertions | PASS |
| 1280x720 GUI lifecycle and pixel assertions | PASS |
| 1024x768 GUI lifecycle and pixel assertions | PASS |
| 640x480 GUI lifecycle and pixel assertions | PASS |
| Independent application compilation and update | PASS |

The independent update test compiled a modified ColorDemo application in a separate directory using only the public SDK. The updated application changed its initial color from red to purple. QEMU pixel assertions confirmed that the changed executable was loaded and executed successfully, while the kernel, production ISO and original application binaries remained unchanged.

### Verified artifact SHA256

- Kernel: 3cc2954a1e122e4b01679de5dc07cd0cc2b6d36197922d932919a8d6465f7a6e
- Production ISO: c27ce02032c1b1294dde5e797dc5b4f216db945a73d6b03333439a2a9766fe9f
- Original ColorDemo: 31f1482c6c1f7826d11627a97d4edbd15293aafd73f446b9f901e7d467d58cc2
- Independently updated ColorDemo: 765f1cb2598ae65a46387ac009a0a749ed7139a5d44ecf9fdb611f19b8ddaa03

### Reproducing acceptance

From the Windows project directory:

```powershell
.\build.bat grubiso
python .\test_memory_qemu.py
python .\test_counter_qemu.py
python .\validate_counter_user.py
python .\test_multi_app_qemu.py
python .\test_sdk_resolution.py
python .\test_sdk_acceptance.py
```

The final test produces independent ISO images, screenshots and serial logs under build/sdk-acceptance. The production ISO remains build/yuanxiangos.iso.

Acceptance covers the current educational integer-only x86 SDK and its documented limits. Physical hardware and VirtualBox deployment have not been validated during this acceptance run.


## YuanxiangOS Terminal and shared Shell SDK

The native AMD64 Terminal application (`apps/terminal`, application ID 6) runs in Ring 3 and uses the existing event-driven GUI SDK. The original built-in console has been removed. The native Terminal application uses its original Terminal icon and retains application ID 6.

### Shared Shell components

- `yuanxiangos/shell.h`: shared command dispatch and basic system information formatting.
- `yuanxiangos/shell_session.h`: session-local working directory, argument parsing and extended commands.
- `yuanxiangos/shell_editor.h`: bounded 128-character input, cursor movement, backspace, 16-entry command history and unique-prefix completion.
- `yuanxiangos/shell_path.h`: absolute and relative path normalization, parent directory traversal and path capacity validation.
- `yuanxiangos/system_query.h`: fixed-width read-only system query interfaces.

### Native AMD64 system calls

| ID | Call | Purpose |
|---|---|---|
| 44 | QueryMemory | Physical memory page statistics |
| 45 | QueryProcesses | Bounded process information snapshot |
| 46 | FileStat | Read-only file or directory metadata |
| 47 | FileList | Indexed directory enumeration |
| 48 | FileRead | Bounded stateless file reading |

Existing syscall numbers and ABI version 0x00040000 remain unchanged. New interfaces validate user memory spans and structure sizes. Paths are limited to 128 bytes including the terminator, process snapshots to 16 entries, and individual file reads to 512 bytes. No kernel addresses are exposed through these structures.

### Terminal usage

Supported commands: help, version, netstat, uptime, clear, exit, ls, cd, pwd, cat, ps and free. File operations are read-only. The cat command limits output to 4096 bytes. Network status requires a supported network backend. The desktop Terminal provides a bounded text history and uses the existing WaitEvent-based GUI event loop.

### Validation

QEMU confirmed two successful Ring 3 system query validation runs, existing ABI compatibility, application startup, first-frame rendering, keyboard input, process exit and memory reclamation. The automated test `tests/x86_64/test_terminal_gui.py` now requires the system query and original UserProbe success markers before testing desktop interaction.

The new calls are additive AMD64 extensions; applications using them must run on a kernel implementing these calls. They do not provide a POSIX filesystem, arbitrary process execution or a general-purpose Unix terminal subsystem.


## Default network support

Native AMD64 network services are enabled by default. Existing syscall numbers, the 16-byte Network::Status structure and the SDK ABI version remain unchanged.

NetworkStatus returns NotImplemented when the stack is excluded from the build, NoNetworkAdapter (-19) when no supported link driver is registered, and NetworkUnavailable (-100) when the network stack has not initialized. Successful queries report the current IPv4 address, netmask, gateway and link state. A zero IPv4 address with an active link indicates that DHCP configuration is still pending.

The native Socket API remains available to Ring 3 applications. Inbound listening continues to require explicit authorization. Applications must handle unavailable interfaces and asynchronous address configuration rather than assume networking is ready immediately after boot.


## SSH service management API

The native AMD64 SDK adds two system calls without changing the existing ABI version or previous syscall numbers:

| ID | Interface | Purpose |
|---|---|---|
| 49 | SSHServiceStatus | Query deployment and service lifecycle status |
| 50 | SSHServiceControl | Request asynchronous service start or stop |

The yuanxiangos/ssh.h header provides service_status() and service_enable(). ServiceStatus is a fixed-width 28-byte structure containing configured, enabled, state, pid, port, exit_code and network_ready fields. It contains no credential material.

Both management calls require the kernel-established local Terminal application identity. Unauthorized processes receive PermissionDenied. Remote SSH sessions cannot manage the service. Control requests are processed in kernel main context, and callers must query status to determine completion.

SSHGetConfiguration retains its existing one-shot, PID-bound authorization mechanism. Private deployment configuration is excluded from the public guest filesystem. Standard ISO builds include SSHService.xap but do not enable the listener without explicit provisioning.

See docs/YUANXIANGOS_SSH_DEPLOYMENT.md for deployment configuration, private image builds, authentication and operational restrictions.


## Core Runtime and non-graphical applications

AMD64 process scheduling and networking now run independently of Pacific presentation. Native background ELF64 applications may execute without creating windows or registering GUI IPC clients, as demonstrated by the explicit runtime UserProbe diagnostic and the SSH service.

Existing ABI and .xap formats remain unchanged. Use the base syscall, network and system query interfaces for non-graphical applications. Do not rely on UserGUI or GUI events in Headless mode. General-purpose event waiting, service discovery, arbitrary background application launch policies and persistent file APIs are future extensions.

Local Terminal, SSH Exec and SSH PTY now share ShellSession command processing. Headless startup does not grant additional management privileges.

## AMD64 Server Manager SDK

`sdk/include/yuanxiangos/server_snapshot.h` 提供固定容量ServerSnapshot及可注入SnapshotOperations，`collect_snapshot()` 返回0表示成功，负值表示必要查询失败。网络查询是可选项，调用方必须检查network_result。快照为顺序观察而非原子系统事务，不应以跨字段瞬时一致性作为安全决策依据。

`sdk/include/yuanxiangos/server_client.h` 提供统一ServerClient及输出回调，支持`server status`、`service list`、`service status NAME`、`service start NAME`和`service stop NAME`。服务控制成功仅代表请求已接受，必须另行查询最终服务状态。

实际用户态传输仍通过已存在的Service ABI和SystemQuery/Network接口。ServiceInspect与ServiceControl由可信内核启动策略授予，SDK和命令解析均不能自行授予权限。可信Pacific Terminal及显式启用的Headless本地串口可以管理服务；普通SSH ShellWorker不具备此权限。

宿主回归入口：`make -C tests/x86_64 server-snapshot-test server-client-test service-client-test`。

## Phase 7.2 HTTP后台应用与Socket完成语义

- HTTPService.xap是独立Ring3后台应用，不获得管理能力。正式应用集合已包含HTTPService，但默认不监听，只有明确且唯一的yuanxiangos.http=on启动授权允许使用8080端口。
- SDK网络接口支持SocketFinish（AMD64 syscall 66）。该操作用于发送完成后的正常连接结束，仍需遵守接口返回状态及等待语义；原SocketClose保留强制关闭及资源取消语义。
- SocketAccept对未授权所有者继续返回PermissionDenied，不因端点状态而提前返回InvalidArgument。可信监听端口授权由内核管理，普通应用不能自行取得监听权限。
- HTTP应用当前仅支持公开静态GET/HEAD路径/及/health，不提供远程管理或身份认证接口。本阶段不引入TLS或Web管理凭据传输。
- HTTP服务实现约束和验收结果见YUANXIANGOS_PHASE72_ACCEPTANCE.md。

## Unified application startup and standard streams

### Application categories

- GUI: event-driven window application. Existing GUI-only applications may retain the parameterless `_start()` entry and `UserGUI::run()`.
- CLI: command-line application receiving `const UserABI::StartupContext*` at `_start`. Use standard descriptors 0, 1 and 2 for input, output and errors.
- DualMode: one executable supporting explicit GuiMode and CliMode. Desktop launch selects GUI; shell execution selects CLI. SingleInstance applies across both modes.
- Service, Internal and Diagnostic: supervisor-controlled categories. Manifest declarations cannot grant permissions or enable automatic startup.

### StartupContext V1

`startup_view.h` provides `StartupView::bind(context, mapped_bytes, app_id, modes)`. Pass the kernel-provided startup mapping and StartupMaxBytes for the normal unified entry. Check the return value before accessing arguments. The view validates image bounds, alignment, version, application identity, execution mode, vector termination and bounded strings. It is not an arbitrary pointer accessibility checker or a kernel authorization mechanism.

`argc()` includes argv[0]. `argument(i)` and `environment(i)` return bounded NUL-terminated strings or nullptr for invalid indexes. `cwd()` returns the startup working directory. The image supports at most 33 argv entries, 16 environment entries and 4096 aggregate bytes. Individual argument/environment strings allow up to 255 characters plus terminator. The cwd allows up to 127 characters plus terminator. Keep the startup image unchanged while using its view.

### Minimal CLI application

```cpp
#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>
namespace U = YuanxiangOS::UserABI;
namespace S = U::Stdio;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    1000, 0, 0, 0, 0, 0, "Hello CLI", "",
    U::ApplicationType::Cli, U::CliMode,
    U::LaunchPolicy::MultipleInstances, 0, 0, 0, "hello-cli", {}
};

extern "C" [[noreturn]] __attribute__((section(".text.start")))
void _start(const U::StartupContext* context) {
    U::StartupView startup;
    if (U::abi_version() != U::Version ||
        !startup.bind(context, U::StartupMaxBytes, manifest.app_id, U::CliMode) ||
        startup.argc() != 1) U::exit(1);
    const char message[] = "Hello from YuanxiangOS CLI\n";
    const auto result = S::write_all(S::Stdout, message, sizeof(message) - 1, 3000);
    U::exit(result.status == 0 && result.transferred == sizeof(message) - 1 ? 0 : 1);
}
```

Choose a globally unique application ID and command before packaging. Compile using the common user_app.mk rules. Exit status zero indicates successful execution; nonzero indicates failure. Shell output transactions commit only when their execution and publication conditions succeed.

### Standard stream semantics

Raw `Stdio::read` and `Stdio::write` are nonblocking and may transfer fewer bytes than requested. A positive-capacity read returning zero means EOF. WouldBlock requires readiness waiting, not a busy polling loop. Standard descriptors are local to the process and must not be confused with TTY endpoint tokens or VFS handles.

`stdio_stream.h` provides `write_all` and `read_exact`, returning `TransferResult { transferred, status, eof }`. Both use a single relative timeout for the entire operation, measured in kernel ticks, with each syscall transfer capped at 512 bytes. A timeout of 3000 ticks is approximately 30 seconds with the nominal 100 Hz scheduler clock. Read EOF may produce a successful but short transfer; always inspect transferred and eof. Negative status preserves the number of bytes already transferred. Do not retransmit completed bytes. Readable buffered data can coexist with Hangup and must be drained before EOF.

### Reference applications and verified builds

- `apps/color_demo`: GUI-only Canvas and event-driven window example.
- `apps/stdio_probe`: CLI startup validation, standard streams, EOF and backpressure examples, including diagnostic test scenarios.
- `apps/dual_mode_probe`: explicit GUI/CLI dispatch using StartupView and shared bounded output helpers.

From the repository root under Linux/WSL:

```sh
make -C apps/color_demo ARCH=x86_64 OUT=../../build/sdk-examples all inspect
make -C apps/stdio_probe ARCH=x86_64 OUT=../../build/sdk-examples all inspect
make -C apps/dual_mode_probe ARCH=x86_64 OUT=../../build/sdk-examples all inspect
```

The unified runtime supports bounded two/three-stage pipelines, background jobs, transactional output redirection and session-owned temporary files. These are shell/runtime facilities rather than independent application authorization mechanisms. Stage 10 acceptance exercises the reference applications in real QEMU Ring 3 GUI, local Terminal and SSH execution. Physical hardware and production security certification are separate acceptance concerns.
