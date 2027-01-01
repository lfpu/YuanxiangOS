# Developer SDK project status

Updated: 2026-12-31

## Development baseline

YuanxiangOS Developer SDK 1.0.0-dev has completed its functional implementation and local development acceptance. Do not repeat the implementation or successful acceptance stages unless subsequent changes require regression testing.

- Windows-native AMD64 ELF64 application compilation without WSL or kernel source dependencies.
- LLVM/Clang/LLD/clangd 23.1.7, CMake 4.3.1, Ninja 1.13.2, self-contained .NET 8.0.34 CLI.
- Fifteen public SDK headers, existing linker contract, ABI 0x00040000, Manifest V2 and StartupContext V1 preserved.
- Minimal integer-only compiler memory runtime: memset, memcpy, memmove and memcmp.
- Four application templates: GUI, CLI, DualMode and supervisor-controlled Service.
- CLI commands: doctor, sdk version, new, build, clean, inspect and pack.
- YuanxiangOS VS Code Extension 1.0.0, eight commands, actual Extension Host build acceptance and clangd integration. Standalone semantic analysis: zero errors.
- Final distribution template builds: 8/8 PASS. CLI positive/negative tests: 29/29 PASS. Environment transformations: 5/5 PASS.
- QEMU Desktop, local Terminal, DualMode GUI/CLI, Headless SSH and existing authorized HTTPService compiled by native LLVM: PASS. Unauthorized generic Service execution remains denied.
- Isolated original GCC/WSL kernel and application regression: PASS.
- Original production kernel, public hybrid ISO, private SSH ISO and EFI image hashes unchanged. Existing OS source and original build rules unchanged.

## Deliverables

Local package: build/developer-sdk/YuanxiangOS-SDK-1.0.0-dev-win-x64.zip

SHA256: 7c8a713c1ced18a2b1edbcf7fdc0457be2affc41a034ef4a87b8a033d104344a

Size: 403172991 bytes.

Source implementation: sdk/developer/

Quick start: sdk/developer/QUICK_START.md

Acceptance report: sdk/developer/ACCEPTANCE.md

Architecture documentation: docs/DEVELOPER_SDK_1_0.md

## Remaining release gates

Public redistribution review and YuanxiangOS licensing terms require project-owner approval. Nineteen third-party notice files have been collected. Do not change redistributionApproved to true automatically. Persistent user environment integration has only been tested through pure transformation tests and isolated setup with NoEnvironment.

Online application installation, remote deployment, remote debugging, arbitrary Service registration, POSIX compatibility and native self-hosted compilation are future work, not implemented capabilities of SDK 1.0.

## Public release gate implementation

Product model selected by the project owner: closed-source operating system, free SDK and open application ecosystem. The public release engineering workflow is implemented and tested.

New modules:
- release_gate.py: candidate integrity, policy, notice provenance and structured review validation.
- release_content.py: public source allowlist, candidate path restrictions, credential-pattern checks and VSIX inspection.
- publish_sdk.py: approval-required public archive generation, without modifying the candidate or uploading artifacts.
- archive_candidate.py: immutable development candidate archive and checksum generation.
- tests/test_release_gate.py: isolated positive and negative regression tests.

Latest development candidate: build/developer-sdk/YuanxiangOS-SDK-1.0.0-rc2-licensing-win-x64.zip

Archive size: 251297853 bytes.

Archive SHA256: 28b57715df6d52cf58e9c25d7681f55470ee9d4a8e379244430f16e4e6512202

Candidate manifest SHA256: 4dd6919da0132f82b1b7f7bc7dc4974e643d0cd8f0b43b5a4648bbd4fdca678a

Acceptance: 15/15 release-gate regression tests, 8/8 application builds, 4/4 application archives, real candidate rejection without approval, isolated installation/uninstallation and clangd semantic analysis. 12780 candidate files and 19 third-party notice hashes verified.

The candidate omits six unnecessary LLVM DLLs, unsupported compiler runtime resources and two upstream CMake temporary signing key containers. Existing OS architecture and application ABI remain unchanged. No new full QEMU matrix was executed for RC2. The current kernel binary differs from the historical previous SDK baseline; no pre-task binary snapshot was captured and no historical binary equality is claimed.

Remaining public release authorization: authorized first-party ownership and license grant confirmation, full third-party license obligation review and exact-candidate approval. Use licensing/release-review.template.json and docs/SDK_PUBLIC_RELEASE_GUIDE.md. Do not create artificial approval records or automatically flip redistributionApproved. No upload, Git commit or push was performed.
