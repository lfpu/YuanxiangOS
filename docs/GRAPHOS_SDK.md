# GraphOS SDK V4

## 1. Overview

GraphOS supports independently compiled 32-bit x86 GUI applications. Applications are static ELF32 ET_EXEC binaries with the .gapp extension, loaded into private Ring 3 address spaces. The current syscall ABI is 0x00030000 and application manifest version is 1.

New user applications do not require kernel-side callbacks, application-specific registration code, or recompilation of the kernel. GRUB supplies binary files to the read-only /Applications directory at boot. Application discovery validates each executable and its manifest before registering its metadata. The process itself is created when the user launches the application.

## 2. SDK layout

- sdk/include/graphos/syscall.h: low-level INT 0x80 wrappers and ABI constants.
- sdk/include/graphos/gui_ipc.h: pointer-free GUI events, client information and draw commands.
- sdk/include/graphos/user_manifest.h: application metadata and declaration macro.
- sdk/include/graphos/user_gui.h: reusable Canvas, event loop, hit testing and log helpers.
- sdk/linker/user_i386.ld: standalone ELF32 executable linker script.
- sdk/build/user_app.mk: common application build rules.
- sdk/build/package_iso.py: independent application and kernel ISO packaging.
- apps/color_demo: standalone user GUI example using only SDK headers.
- apps/counter_user: migrated Counter with the original UI preserved through local user-space adapters.

The legacy application.h, app_services.h, compatibility_v1.h and module_abi.h describe trusted compatibility interfaces. They must not be interpreted as permission to invoke kernel function pointers from Ring 3.

## 3. Toolchain

Use Linux or WSL Ubuntu with g++, 32-bit compiler headers, binutils, make, Python 3, grub-pc-bin, grub-common and xorriso. Windows QEMU is used for automated integration testing in this repository.

Build an SDK example:

```sh
make -C apps/color_demo all inspect
```

The resulting file is build/applications/ColorDemo.gapp. The inspect target prints ELF headers, section headers, segment permissions, manifest bytes and undefined symbols. A valid standalone binary has no unresolved symbols.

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
#include <graphos/user_gui.h>
namespace U = GraphOS::UserABI;
namespace G = GraphOS::UserGUI;

GRAPHOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    100, U::ShowInDock | U::ShowInLauncher | U::Minimizable,
    320, 240, 280, 200, "Hello", "Hello GraphOS"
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

The fixed 136-byte manifest is stored in the .graphos.manifest ELF section. It contains the magic GAPP, manifest version, structure size, syscall ABI version, AppId, flags, default and compact window sizes, a 32-byte name and 64-byte title. Strings must be nonempty, NUL-terminated printable ASCII.

Window dimensions must be within 152–1920 pixels wide and 112–1080 pixels high. The window manager can further clamp dimensions to the available screen work area.

Flags describe Dock visibility, Launcher visibility, minimizing, maximizing and resizable metadata. At least one launch surface is required. Interactive border resizing is not yet implemented. Duplicate AppIds, unsupported flags and incompatible ABI versions are rejected.

## 6. GUI programming

The SDK calls start once after checking CPL3 and ABI compatibility. The event callback returns true when application state changes and a redraw is needed. The draw callback receives a Canvas and current client dimensions. Coordinates are relative to the window client area, not the screen.

Canvas operations include fill_rect, draw_rect, rounded_rect, text and line. RGB colors use 0xRRGGBB. A frame contains up to 64 commands; each text command supports up to 63 ASCII characters plus the terminator. Invalid or overflowing command buffers are rejected as a whole. Stale frame generations are retried by the SDK event loop.

MouseDown, MouseUp, PointerCancel and FocusLost are important for correct button capture. Update state only after a valid press and release sequence. The Colors example demonstrates this pattern. Keep callbacks bounded so the scheduler can share CPU time among applications.

The kernel owns real windows, clipping, framebuffer access and resource handles. The application submits drawing commands through syscalls. It never receives a framebuffer pointer or supervisor callback addresses.

## 7. Independent packaging

The SDK packager accepts an existing kernel and an explicit list of application binaries. For example, run from the GraphOS repository root:

```sh
python3 sdk/build/package_iso.py \
  --kernel build/kernel.bin \
  --grub bootloader/grub.cfg \
  --output build/custom.iso \
  build/applications/Counter.gapp \
  build/applications/UserProbe.gapp \
  build/applications/CounterUser.gapp \
  build/applications/ColorDemo.gapp
```

Append your independently compiled Hello.gapp to this argument list. There is no need to modify kernel source code or manually add module statements to grub.cfg.

The packager generates explicit GRUB module statements in a fresh temporary staging directory, checks the generated configuration and verifies the extracted ISO contents byte-for-byte before replacing the requested output. It accepts at most 16 boot applications with unique case-insensitive basenames.

Counter.gapp and UserProbe.gapp are trusted regression fixtures, not normal third-party GUI applications. Keep the trusted fixtures unchanged when preparing development images. The legacy Counter module is executed only during the compatibility self-test; ordinary production discovery does not execute arbitrary ET_DYN modules in Ring 0.

## 8. Execution and isolation limits

- Private user address spaces with process-owned physical pages.
- Read-only executable pages and a guarded user stack.
- User image base 0x40000000; stack top 0xBFFFF000; 16 KiB user stack.
- Up to 16 process slots; each process owns at most 256 image/stack pages.
- Round-robin scheduling with a nominal 100 Hz PIT and five-tick maximum quantum.
- User pointers and window ownership are checked at syscall boundaries.
- Faulted or exited processes are reaped in supervisor context.
- The current ABI is integer-only. CR0.TS prevents ordinary user floating-point/SIMD state access; floating-point context switching is not implemented.
- No POSIX libc, C++ exceptions, RTTI, general user heap allocator, dynamic linking, persistent filesystem writes, networking or arbitrary window creation is provided by this SDK version.
- Non-PAE paging does not provide hardware NX enforcement. The ELF loader rejects writable/executable segment combinations, but this is not equivalent to hardware execute protection.

This SDK is an educational operating-system development baseline, not a production security sandbox.

## 9. Repository build

Windows: run build.bat grubiso. Linux/WSL: run make iso. The production image is build/graphos.iso.

See USER_SYSCALL_ABI.md, USER_MODE_ARCHITECTURE.md and ELF_APPLICATION_FORMAT.md for lower-level implementation details.

## 10. Final acceptance results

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

The final test produces independent ISO images, screenshots and serial logs under build/sdk-acceptance. The production ISO remains build/graphos.iso.

Acceptance covers the current educational integer-only x86 SDK and its documented limits. Physical hardware and VirtualBox deployment have not been validated during this acceptance run.
