# YuanxiangOS Developer SDK 1.0.0-dev - Component Inventory

| Component | Version | Purpose | Origin |
|---|---|---|---|
| YuanxiangOS Developer CLI | 1.0.0-dev distribution | Project creation and build orchestration | sdk/developer/cli |
| YuanxiangOS Public SDK | ABI 0x00040000 | Native application interfaces | sdk/include/yuanxiangos |
| LLVM / Clang / LLD / clangd | 23.1.7 | Windows native AMD64 ELF cross toolchain | llvm/llvm-project, llvmorg-23.1.7 |
| CMake | 4.3.1 | Independent application build configuration | Kitware CMake distribution |
| Ninja | 1.13.2 | Native build execution | ninja-build/ninja, v1.13.2 |
| Microsoft.NETCore.App.Runtime.win-x64 | 8.0.34 | Self-contained CLI runtime | Official NuGet runtime package |
| YuanxiangOS VS Code Extension | 1.0.0 | Editor commands and build tasks | sdk/developer/vscode |
| LLVM clangd VS Code Extension | 0.6.0 tested | Editor language-server client | VS Code Marketplace, installed separately |

The YuanxiangOS extension does not ship Node.js runtime or npm development dependencies. The LLVM clangd Marketplace extension is not bundled as a third-party VSIX. YuanxiangOS uses its bundled clangd executable after the editor client has been installed separately.

The SDK distribution contains only user-mode public headers selected by the explicit allowlist, application templates, compiler-support memory routines, build tools, documentation and installer scripts. Kernel sources, private SSH deployment images, credentials and privileged internal SDK interfaces are excluded.

## Release status

This is a local development distribution. Collected third-party notices must be reviewed against the actual shipped binaries, including bundled runtime components and toolchain resources. Public redistribution is not approved by the packaging script. The YuanxiangOS project's own licensing and distribution terms must also be explicitly selected before publication.
