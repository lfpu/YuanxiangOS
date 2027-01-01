# YuanxiangOS Licensing and Developer Ecosystem Policy

## 1. Product model

YuanxiangOS adopts a closed-source operating system, a free developer SDK, and an open application ecosystem.

This policy defines the intended product and distribution model. It does not override third-party licenses or grant rights to materials that the YuanxiangOS project does not own or control. Specific license texts accompany each authorized distribution.

## 2. Closed-source operating system

The YuanxiangOS kernel, bootloader, hardware abstraction layer, privileged system services, internal implementation source code and private development infrastructure remain proprietary to the extent owned by the YuanxiangOS project. Public SDK availability does not grant a right to obtain, reproduce or redistribute proprietary OS source code. Third-party materials retain their original licenses. Operating system binary distribution is governed separately and is outside the SDK release approval.

## 3. Free developer SDK

The YuanxiangOS Developer SDK is intended to be available without purchase fees, subscription fees or per-application royalties for personal, educational, research and commercial application development.

The explicitly designated first-party public headers, application templates, user-mode support runtime, application linker script and CMake integration are intended to be MIT-licensed. The compiled developer CLI, first-party VS Code extension and SDK installation tools are intended to be distributed under the YuanxiangOS Developer SDK license terms. Their source code is not automatically made public.

Third-party compilers, linkers, language servers, build tools and runtime components retain their respective upstream licenses. YuanxiangOS-specific restrictions must not restrict rights already granted by those licenses.

## 4. Open application ecosystem

Developers may create, distribute and sell their own YuanxiangOS applications under licenses of their choice. The use of public YuanxiangOS interfaces does not by itself require publication of application source code or transfer application ownership to YuanxiangOS.

Developers may distribute authorized application packages through their own websites, repositories, enterprise deployment systems or future application marketplaces. No mandatory YuanxiangOS marketplace, revenue share or SDK royalty is imposed by this policy.

Developers remain responsible for the licenses and rights of dependencies that they incorporate. Application installation, execution and privileged service access remain subject to the existing operating system security and authorization model. An open ecosystem is not unrestricted privileged execution.

## 5. Branding

YuanxiangOS names and logos may be used descriptively to identify application compatibility. Such use does not imply endorsement or official certification. No general trademark ownership or endorsement rights are granted by the SDK.

## 6. Distribution approval

A local development package is not automatically a public release. Public distribution requires verified component provenance, complete applicable license notices, first-party licensing authority, privacy and source-disclosure review, and acceptance evidence for the exact candidate contents.

Approval must be recorded against the candidate manifest digest. Changes to candidate content invalidate an existing approval. The release tooling must fail closed if approval or required evidence is missing. Approval does not upload or publish anything automatically.

## 7. Architectural isolation

This policy does not modify the kernel, scheduler, syscall ABI, Manifest V2, StartupContext V1, public ABI 0x00040000, hardware support or Desktop/Headless runtime boundaries.
