# YuanxiangOS Developer SDK - Windows Quick Start

## 1. Requirements

Windows x64 and Visual Studio Code. The independent SDK includes the YuanxiangOS command-line tool, native LLVM compiler/linker, clangd, CMake, Ninja, public API headers, freestanding memory runtime, project templates and YuanxiangOS VS Code extension. No WSL, Visual Studio C++ toolchain, separately installed .NET runtime, or YuanxiangOS kernel source is required for application development.

This development package is intended for local evaluation. Public redistribution is not approved until the third-party notices and distribution permissions have been reviewed.

## 2. Installation

Extract the SDK distribution to a normal local directory. From that directory, run in PowerShell:

```powershell
.\install.ps1 -InstallExtension
```

The default installation directory is `%LOCALAPPDATA%\YuanxiangOS\SDK\1.0.0-dev`. The installer verifies the distribution file hashes, runs SDK diagnostics and configures the user environment. Existing versions are not overwritten. Restart VS Code and your terminal after installation.

The SDK can also be used directly from its extracted directory by setting YUANXIANGOS_SDK_ROOT and invoking bin/yuanxiangos.exe with its full path.

## 3. Verify installation

```powershell
yuanxiangos doctor
yuanxiangos sdk version
```

## 4. Create your first application

Choose a new application ID that does not conflict with existing applications on your target YuanxiangOS system.

```powershell
yuanxiangos new Hello --type cli --id 10001
cd Hello
code .
```

Available project types: cli, gui, dual-mode and service. Application source files are under src/, project metadata is in yuanxiangos.toml and the common CMake project controls compilation.

## 5. Build in VS Code

Open the command palette with Ctrl+Shift+P. Select YuanxiangOS: Select SDK if needed. Run YuanxiangOS: Build Release. Use YuanxiangOS: Configure clangd to connect the bundled language server to the LLVM clangd extension. The initial build generates the compilation database and project metadata header. Ctrl+Shift+B runs the default Release task in the generated workspace.

If the Marketplace reports a TLS issuer certificate error, consult your administrator's trusted CA configuration. On compatible VS Code/Node versions, NODE_USE_SYSTEM_CA=1 can enable use of the Windows system trust store. Do not disable certificate validation.

## 6. Build using the command line

```powershell
yuanxiangos build --release
yuanxiangos build --debug
yuanxiangos inspect .yuanxiangos-build/Release/applications/Hello.xap
yuanxiangos pack .yuanxiangos-build/Release/applications/Hello.xap Hello.zip
```

The output is an AMD64 ELF64 static executable with the .xap extension, Manifest V2 and YuanxiangOS ABI 0x00040000. The ZIP includes the executable, SHA256 and package metadata. It is not an installed application.

Use yuanxiangos clean to remove generated project build files. It does not remove source files.

## 7. Application execution

The existing YuanxiangOS runtime discovers compatible boot-supplied applications in /Applications. Use an authorized isolated ISO packaging workflow to add applications to the current target image. Ordinary CLI applications can then run from Terminal or authenticated SSH by their canonical command. GUI applications require Desktop mode. DualMode uses the launch context to select GUI or CLI. Service execution requires existing trusted supervisor authorization; metadata alone grants no authority.

Online installation, remote deployment, arbitrary Service registration and remote source-level debugging are not implemented by SDK 1.0.

## 8. Programming constraints

Use freestanding C++17 and public YuanxiangOS API headers. The current application runtime is integer-only; floating point, SIMD, exceptions, RTTI, general-purpose libc, dynamic linking and arbitrary POSIX APIs are unsupported. The SDK includes only minimal compiler-support memory operations: memset, memcpy, memmove and memcmp. Kernel resource and permission constraints remain authoritative.

## 9. Uninstallation

Run uninstall.ps1 from the installed SDK version directory. It removes matching installed files and that version's environment entries, preserving other SDK versions, projects, modified files and VS Code extensions.
