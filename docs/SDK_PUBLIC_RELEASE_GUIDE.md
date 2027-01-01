# YuanxiangOS SDK Public Release Guide

## Product policy

Closed-source operating system, free developer SDK, open application ecosystem. Developers retain the right to select their own application licenses. No mandatory SDK fee, application royalty or marketplace revenue share is imposed. Existing system security and service authorization remain unchanged.

The first-party SDK license texts and MIT scope are documented in docs/LICENSING_POLICY.md and sdk/developer/licensing/. The project owner must confirm authority to grant these rights. Third-party license obligations remain independent.

## Release workflow

1. Assemble a new development candidate using sdk/developer/package_sdk.py. Do not overwrite a previously accepted distribution.
2. Run the mechanical release inspection:

```powershell
python sdk/developer/release_gate.py --distribution build/developer-sdk/YuanxiangOS-SDK-1.0.0-rc2-licensing-win-x64
```

3. Run functional acceptance against that exact candidate. Retain test results, component provenance and licensing review evidence outside the distributed SDK.
4. Copy sdk/developer/licensing/release-review.template.json to a private review location outside the candidate directory. Record the exact candidateManifestSha256 and sdkVersion reported by the inspection. Complete the reviewer identity, UTC timestamp, mandatory checklist and evidence references only after actual review. Resolve all outstanding issues before marking approval true.
5. Generate the authorized public archive locally:

```powershell
python sdk/developer/publish_sdk.py --distribution build/developer-sdk/YuanxiangOS-SDK-1.0.0-rc2-licensing-win-x64 --review build/developer-sdk/approved-release-review.json --output build/developer-sdk/YuanxiangOS-SDK-1.0.0-public-win-x64.zip
```

The review file in this example must be independently completed by an authorized reviewer; it is not supplied or automatically approved by the release tooling.

6. Retain the review record, archive SHA256, verified candidate manifest and functional acceptance evidence privately. The public ZIP and checksum are generated locally. Publication to a website, GitHub or VS Code Marketplace requires a separate deliberate action.

## Failure behavior

Missing notices, unexpected files, hash mismatches, invalid policy metadata, incomplete review fields, stale candidate approvals and unresolved issues prevent creation of a public-release archive. Candidate contents are not modified by the public packager. Any candidate content modification requires a fresh review of the new manifest digest.

## Scope of protection

The release gate is a local engineering and approval workflow, not DRM or an authenticated legal-signature service. File allowlists, hashes, credential-pattern scanning and VSIX inspection reduce accidental disclosure risks but cannot establish ownership, detect all secrets or prove complete license compliance. Restrict access to real approval records through normal repository and release-management controls. Never substitute synthetic unit-test approval records for real authorization.

Local development, native application compilation and execution do not require a public release approval. The original development-only ZIP remains usable.
