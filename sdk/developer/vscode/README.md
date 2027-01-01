# YuanxiangOS Developer SDK for Visual Studio Code

Create and compile YuanxiangOS native AMD64 applications directly on Windows using the independently installed YuanxiangOS Developer SDK. No WSL or kernel source is required for application compilation.

## Quick start

1. Install the YuanxiangOS Developer SDK and this local VSIX extension.
2. Run `YuanxiangOS: Select SDK` and select the directory containing `sdk.json`.
3. Run `YuanxiangOS: Check SDK`.
4. Run `YuanxiangOS: Create Application` and select CLI, GUI, DualMode or Service.
5. Choose an application ID unique within the target system.
6. Open the created project and run `YuanxiangOS: Configure clangd`.
7. Run `YuanxiangOS: Build Release` or `YuanxiangOS: Build Debug`.
8. Use `YuanxiangOS: Inspect Application` to inspect the generated `.xap` file.

Build output is stored in `.yuanxiangos-build/Release/applications` or `.yuanxiangos-build/Debug/applications`. Release builds also generate the compilation database used by clangd.

A Service application requires explicit supervisor authorization. Building a Service does not grant runtime capabilities or listener ownership.

This extension does not implement online installation, remote deployment or source-level debugging. Application binaries remain subject to the existing YuanxiangOS runtime and security policies.

Development release: local testing only until release acceptance and licensing review are complete.
