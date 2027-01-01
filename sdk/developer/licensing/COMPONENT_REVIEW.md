# SDK component redistribution review

## Verified inventory observations

- LLVM 23.1.7: seven explicitly selected executables, six DLLs copied by wildcard, and Clang resource files. Five upstream notice files collected. The wildcard currently includes liblldb.dll and libomp.dll, whose component-specific licensing coverage has not been established. Minimize the distribution after dependency inspection and functional regression testing.
- CMake 4.3.1: five executables and installed share/doc trees. Primary license and ten associated third-party notices collected. Review the complete upstream distribution obligations, including documentation and auxiliary resources.
- Ninja 1.13.2: standalone ninja.exe and upstream COPYING file collected.
- .NET 8.0.34: self-contained YuanxiangOS console CLI. Core runtime LICENSE.TXT and THIRD-PARTY-NOTICES.TXT collected. ASP.NET Core and Windows Desktop runtime packages also appear in restore download metadata; this alone does not establish that their code is embedded in yuanxiangos.exe. Review the actual publish dependency manifest and bundle contents.
- YuanxiangOS VS Code Extension 1.0.0: existing package declares UNLICENSED and no runtime or extension dependencies. Update its first-party license metadata, include the proposed SDK license, rebuild the VSIX and inspect the resulting archive.
- The external clangd Marketplace extension is not redistributed by YuanxiangOS. Its independent installation remains subject to its own terms.

All 19 previously collected notice files passed SHA256 verification. This establishes collected-file integrity only, not license completeness or legal authorization.

## Release requirements

Before approving a public candidate, the authorized reviewer must confirm actual component versions and origins, applicable license texts, copyright notices, any source or attribution obligations, first-party ownership and licensing authority, and that no private material is exposed. Evidence must identify the exact candidate manifest digest. Any unresolved obligation keeps the candidate in development-only state.

No automated scan or successful build is equivalent to legal approval. Public release approval must be separate from local development acceptance.

## Additional binary inspection

The Windows Release CLI dependency manifest identifies only yuanxiangos/1.0.0 and runtimepack.Microsoft.NETCore.App.Runtime.win-x64/8.0.34. ASP.NET Core and Windows Desktop appear in restore metadata but not the examined Release runtime dependency manifest.

The seven required LLVM executables have no observed static imports of the six separately bundled LLVM DLLs. This does not exclude optional dynamic loading. The release candidate will therefore omit wildcard DLL copying and retain only Clang builtin header resources, subject to compiler, clangd and application regression tests. Windows-specific compiler runtime libraries and Fortran module files are outside the supported freestanding C++17 AMD64 ELF development scope. Existing development packages remain unchanged.

The previous VSIX declares UNLICENSED. A rebuilt candidate must instead carry the proposed first-party SDK license and corresponding package metadata. No third-party Marketplace extension is embedded.

## Candidate content gate observation

The first licensing candidate was rejected because the installed CMake distribution contains Templates/Windows/Windows_TemporaryKey.pfx under its share tree. Regardless of whether this upstream file is a demonstration signing key, YuanxiangOS does not require it for freestanding AMD64 ELF builds. The packaging process now excludes forbidden credential-container and private-artifact filenames from copied CMake resources. The content gate remains unchanged and continues to reject such files if they appear in a candidate. The rejected candidate is preserved separately for diagnostic comparison. A new candidate requires fresh integrity checks and functional acceptance.
