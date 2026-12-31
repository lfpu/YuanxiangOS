# GraphOS Developer SDK for Visual Studio Code

Create and compile GraphOS native AMD64 applications directly on Windows using the independently installed GraphOS Developer SDK. No WSL or kernel source is required for application compilation.

## Quick start

1. Install the GraphOS Developer SDK and this local VSIX extension.
2. Run `GraphOS: Select SDK` and select the directory containing `sdk.json`.
3. Run `GraphOS: Check SDK`.
4. Run `GraphOS: Create Application` and select CLI, GUI, DualMode or Service.
5. Choose an application ID unique within the target system.
6. Open the created project and run `GraphOS: Configure clangd`.
7. Run `GraphOS: Build Release` or `GraphOS: Build Debug`.
8. Use `GraphOS: Inspect Application` to inspect the generated `.gapp` file.

Build output is stored in `.graphos-build/Release/applications` or `.graphos-build/Debug/applications`. Release builds also generate the compilation database used by clangd.

A Service application requires explicit supervisor authorization. Building a Service does not grant runtime capabilities or listener ownership.

This extension does not implement online installation, remote deployment or source-level debugging. Application binaries remain subject to the existing GraphOS runtime and security policies.

Development release: local testing only until release acceptance and licensing review are complete.
