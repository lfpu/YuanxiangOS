# SDK public release gate engineering acceptance

## Candidate identification

- Candidate: YuanxiangOS-SDK-1.0.0-rc2-licensing-win-x64
- SDK version: 1.0.0-dev
- Candidate manifest SHA256: 4dd6919da0132f82b1b7f7bc7dc4974e643d0cd8f0b43b5a4648bbd4fdca678a
- Distribution file count: 12780
- Public first-party source files verified: 27
- Third-party notice hashes verified: 19
- Product policy: closed-source OS, free SDK, open application ecosystem

## Engineering acceptance

| Gate | Result |
|---|---|
| Distribution inventory and SHA256 | PASS |
| Free SDK and developer-controlled application licensing metadata | PASS |
| Public source allowlist and source-file hashes | PASS |
| Forbidden path and credential-pattern checks | PASS |
| VSIX license metadata and embedded license | PASS |
| Release gate unit tests | 15/15 PASS |
| Unauthorized public packaging rejection | PASS, synthetic fixture |
| Authorized public packaging branch | PASS, synthetic fixture only |
| Isolated SDK installation, relocation and uninstallation | PASS, 133.8 seconds |
| CLI, GUI, DualMode and Service Debug/Release builds | 8/8 PASS |
| Native ELF and Manifest V2 inspection | 8/8 PASS |
| Application ZIP generation | 4/4 PASS |
| clangd semantic analysis | PASS |

## Distribution minimization

The new candidate excludes six optional LLVM DLLs, nonessential Windows compiler runtime resources and two CMake TemporaryKey.pfx files. RC1 was correctly rejected before these CMake files were removed from the packaging inputs. RC2 passed the unchanged forbidden-content gate.

## Existing OS boundary

No operating system source, ABI, scheduler, syscall interface or original build rule was changed by this licensing task. The kernel Git diff is empty. Current build/kernel.bin SHA256 is B001E26EF9CE9514A5FBEE714251E87D4B83967959FB2C4C886C3BECA93900DC, which differs from the historical previous SDK acceptance hash. No matching pre-task binary snapshot was captured for this licensing task, so historical production binary equality is not asserted. No system image was rebuilt or overwritten by the licensing task.

The prior SDK runtime QEMU evidence remains historical evidence. This licensing candidate has new Windows-native compilation, installation, ELF inspection and editor analysis acceptance; it has not undergone a new full QEMU runtime acceptance matrix.

## Human authorization status

Engineering gate implementation and technical review are complete. Public release authorization remains pending actual first-party ownership and license authority confirmation, complete third-party obligations review, private-content review and acceptance of the exact candidate. No real approval record has been fabricated. The candidate remains development-only with redistributionApproved=false.

Synthetic release tests demonstrate control-flow correctness and do not authorize public distribution.

## Final candidate archive

- Archive: build/developer-sdk/YuanxiangOS-SDK-1.0.0-rc2-licensing-win-x64.zip
- Archive size: 251297853 bytes (approximately 239.7 MiB)
- Archive SHA256: 28b57715df6d52cf58e9c25d7681f55470ee9d4a8e379244430f16e4e6512202
- Candidate manifest SHA256 remains 4dd6919da0132f82b1b7f7bc7dc4974e643d0cd8f0b43b5a4648bbd4fdca678a.
- All archived files were verified individually against the original candidate manifest.
- Real RC2 public packaging with the unapproved review template was rejected specifically because public redistribution is not approved. No public archive or checksum was generated.

The candidate archive is a verified local development artifact, not an approved public release. Compared with the previous 403172991-byte development archive, the new archive is approximately 37.7% smaller.
