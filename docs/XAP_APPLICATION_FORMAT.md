# YuanxiangOS XAP Application Format

## Purpose

`.xap` is the canonical native application extension for YuanxiangOS. It replaces the historical `.gapp` extension for newly built applications, boot modules, SDK outputs and runtime application paths.

This migration changes the filename convention, not the executable architecture. XAP is not a ZIP container and is not compatible with unrelated platforms that use the same extension.

## Binary contract

| Property | Contract |
|---|---|
| CPU architecture | AMD64 / x86_64 |
| Ordinary application format | Little-endian ELF64 static ET_EXEC |
| Manifest section | `.yuanxiangos.manifest` |
| Historical manifest section | `.graphos.manifest`, accepted by existing compatibility validation |
| Manifest magic | `0x50504147` (GAPP, little-endian), unchanged |
| Manifest version | 2 |
| Manifest size | 320 bytes |
| Syscall ABI | `0x00040000` |
| StartupContext | Version 1 |
| Application types | GUI, CLI, Service, DualMode, Internal, Diagnostic |
| Distribution archive | Optional ZIP containing an XAP executable and package metadata |

The trusted native Counter compatibility fixture remains ELF64 ET_DYN and retains its existing restricted execution policy. Renaming it to Counter.xap does not make arbitrary ELF64 ET_DYN files eligible for Ring 0 execution.

## Build and execution

The native Makefile SDK and Windows Developer SDK produce files such as `ColorDemo.xap`, `Terminal.xap` and `Hello.xap`. GRUB packages boot applications under `/boot/apps/`; the guest exposes them under `/Applications/`.

Terminal and SSH keep their existing manifest command names and aliases. Explicit application paths use the new extension, for example `/Applications/Hello.xap`.

The filename extension is not authorization. Existing ELF validation, Manifest validation, Registry identity, SHA-256 checks, capability checks, supervisor-only launch restrictions and process isolation remain mandatory.

## Legacy migration

Existing compatible `.gapp` binaries may be copied to a new `.xap` filename without rewriting their payload. They must still pass the same validation and trust requirements as newly built applications. Renaming does not upgrade an obsolete ABI, grant privileges or create a trusted application identity.

New images intentionally use `.xap` names. Existing historical images, releases and deployment identities remain untouched. Migrate the kernel, bundled application names and packaging tools together.

## Documentation precedence

This document supersedes historical `.gapp` naming conventions in earlier architecture and acceptance records. Those records retain their original filenames, hashes and test evidence. Any previous description of ELF32 or Manifest V1 reflects its historical implementation stage, not the current AMD64 Manifest V2 contract.

## Acceptance

The XAP migration has passed isolated build and runtime acceptance:

- All nine standard applications are byte-for-byte identical to their pre-migration GAPP binaries, with unchanged ELF types, manifest metadata and SHA-256 digests.
- Eight core ABI, linker, loader and execution validation source files remain byte-for-byte unchanged.
- Desktop and Headless hybrid images contain nine XAP applications and no GAPP payloads.
- QEMU startup matrix: 12/12, covering BIOS, UEFI x64 and UEFI IA32, with networking enabled and disabled in both runtime modes.
- Host application registry, execution manager, file policy, standard streams, startup context, trusted identity and other relevant regression tests passed.
- Independent Windows CLI checks: 31/31; SDK release security checks: 15/15.
- Four SDK application types built successfully in both Release and Debug configurations. Distribution ZIP verification preserved the original XAP bytes and ABI.
- Native SDK CLI and DualMode CLI execution, GUI Ring3 execution and first-frame rendering passed on Desktop. Unauthorized Service execution was denied.
- Headless SSH executed native CLI applications by command and explicit XAP path, with exact expected output. Unauthorized GUI, Service and management operations remained denied.
- Three standard SSH acceptance configurations and six HTTP policy combinations passed.
- Real Files pointer and keyboard input verified six icon categories, launch of four desktop applications, single-instance activation, reclamation and non-desktop launch rejection.
- A historical ColorDemo GAPP binary was copied to XAP without changing its payload. The new kernel booted successfully and registered the renamed executable with zero Registry rejections.

The acceptance artifacts are under `build/xap-migration/`. Real hardware testing, VS Code Extension Host integration, authorized execution of an independently developed Service application and individual GUI execution of the historical ColorDemo binary were not tested in this migration. Public SDK redistribution remains subject to the existing release approval gates.
