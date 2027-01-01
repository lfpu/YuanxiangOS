# YuanxiangOS Developer SDK 1.0.0-dev - Acceptance Report

## Status

The Windows-native third-party application development workflow has passed functional acceptance. The distribution is a local development release. Public redistribution is not approved pending final licensing review and selection of YuanxiangOS distribution terms.

## Verified capabilities

| Acceptance gate | Result | Evidence |
|---|---|---|
| Independent public SDK export | PASS | 15 public headers, dependency closure and SHA256 inventory |
| Native Windows toolchain | PASS | LLVM 23.1.7, CMake 4.3.1, Ninja 1.13.2 |
| Self-contained CLI | PASS | .NET 8.0.34 win-x64 single-file publish |
| GUI, CLI, DualMode and Service templates | PASS | Eight Debug/Release builds with final distribution-v2 |
| Independent application packaging | PASS | Four application ZIP archives |
| Project metadata and Manifest generation | PASS | Manifest V2, 320 bytes, ABI 0x00040000 |
| Host positive/negative tests | PASS | 29/29 tests including malformed ELF and invalid metadata |
| Non-ASCII paths and contaminated compiler environment | PASS | Independent temporary workspace and minimized PATH |
| Integer-only compiler profile | PASS | Eight binaries passed targeted disassembly screening; not an exhaustive instruction verifier |
| Minimal compiler memory runtime | PASS | memset, memcpy, memmove, memcmp host tests and native HTTP execution |
| VS Code integration | PASS | Real Extension Host, eight commands, actual compilation and clangd configuration |
| Language-server analysis | PASS | clangd 23.1.7, zero semantic errors |
| SDK installation and uninstallation | PASS | distribution-v2 relocation, duplicate rejection, source preservation and version isolation |
| Environment transformations | PASS | Five pure logic tests; actual user registry environment mutation was not exercised |
| Desktop CLI, GUI and DualMode CLI | PASS | QEMU BIOS acceptance, 23.3s |
| DualMode GUI launch and reclamation | PASS | QEMU BIOS acceptance, 19.3s |
| Authenticated Headless SSH | PASS | Exact application output, exit status, path execution and permission denial, 29.2s |
| Existing supervised HTTP service compiled with LLVM | PASS | Headless QEMU protocol acceptance, 30.1s |
| Generic unauthorized third-party Service | PASS | Launch denied as required; arbitrary service registration is not implemented |
| Original GCC/WSL kernel and reference application builds | PASS | Independent output directories, original build rules retained |
| Protected production baseline | PASS | Four original production artifact hashes unchanged |
| Third-party notice collection | PASS | 19 version-matched notice files with provenance and SHA256 |
| Public redistribution review | OPEN | Notice completeness and YuanxiangOS licensing terms require final approval |

## Scope and limitations

No changes to the existing kernel architecture, scheduler, syscall ABI, Manifest V2, StartupContext V1 or Desktop/Headless isolation were necessary. No online application installer, remote deployment, remote debugger, arbitrary supervisor registration, POSIX compatibility or native YuanxiangOS compiler was added.

The QEMU acceptance used the existing production kernel with isolated application sets. Runtime checks preceded the final installer/documentation revisions. The approved scope requires no claims about physical hardware certification or exhaustive instruction safety.

## Production baseline

- kernel.bin: 2C861BB2CA601B264622670EDAC59B90AA3CD27EEA016B9B2251350CB248CCB3
- yuanxiangos-hybrid.iso: 2092EE225D20EF7142731AEF4176FA83876955F950BF5B926BE42C6A0085F138
- private SSH hybrid ISO: A7DA50E2126C93E44C7A5D270DCA4ABBB518FDF77B9CB87269D5C629569CA87A
- efi.img: 16FE4943FE2DE16477A5312D84ECA689D16625D0A1DF0FD9B422034FF4A6867D

Runtime test evidence is maintained locally under build/developer-sdk/runtime. No private SSH configuration or identity is included in the SDK release.

## Final named distribution acceptance

YuanxiangOS-SDK-1.0.0-dev-win-x64 was assembled with the complete development toolchain, documentation, updated environment scripts and 19 collected third-party notice files. Final installation/uninstallation acceptance passed in 113.5 seconds. The relocated SDK built InstalledSmoke.gapp (10368 bytes) using its included LLVM, CMake and Ninja with minimal PATH. Duplicate installation rejection, other-version preservation and user-project preservation passed. Environment transformation tests passed 5/5 without changing the user's actual persistent environment.

The final named directory is ready for local development use. Public redistribution review remains open and is not represented as approved.
