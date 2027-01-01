# YuanxiangOS System Logging and Log Viewer

## Usage

On AMD64 Pacific, open Terminal and enter:

| Command | Purpose |
|---|---|
| `logs` | All retained structured system events |
| `logs http` | HTTP service events |
| `logs ssh` | SSH service events |
| `logs error` | Error-level events |
| `logs runtime info` | Runtime informational events |
| `logs audit warn` | Management audit warnings |

Repeat the command to obtain a fresh snapshot. Terminal retains its existing scrollback navigation.

Open Log Viewer through Files > Applications > LogViewer.xap or the Pacific launcher. The application provides level and source selectors, case-insensitive keyword search, manual refresh, periodic refresh, tail-follow mode, mouse wheel navigation and a draggable scrollbar. Enter refreshes the journal; Escape clears the search.

## Architecture

Both frontends consume the same kernel-owned structured diagnostic journal through SDK `log_client.h` and `log_query.h`.

- LogQuery syscall: 70, interface version 1.
- Fixed ring capacity: 256 records, 40 bytes per record.
- Maximum page size: 8 records.
- Request size: 24 bytes; response size: 368 bytes.
- Sequence-based incremental retrieval and overwritten-record detection.
- Monotonic timestamps in milliseconds, not UTC wall-clock timestamps.
- Four severity levels and ten source categories.
- No dynamic allocation in the kernel journal.
- Current implementation relies on serialized kernel contexts with local interrupt exclusion; independent production SMP writers are outside this acceptance scope.

The journal currently captures runtime readiness, service registry readiness, observed service state transitions, management audit events and serial sink failure/recovery. Arbitrary user-submitted serial text is deliberately not retained. The journal is volatile and does not recover previous boot sessions. Existing persistent logging remains separate.

## Authorization

Trusted executable identities are bound to build-owned SHA-256 digests and executable sizes. Terminal receives ServiceInspect, ServiceControl and LogInspect. Log Viewer receives LogInspect only. A filename or manifest application ID cannot grant privileges. LogQuery validates request sizes, interface version, filters, cursor and user-memory access.

## Build and acceptance

The normal AMD64 ISO, hybrid ISO and private SSH deployment packaging lists now include LogViewer.xap. Build the corresponding kernel and trusted applications together so that their digests match.

Independent validation image: `build/log-development/desktop.iso`.

Verified results:

- Host log buffer test: PASS, including overwrite detection, ordered paging, incremental reads, filters and invalid requests.
- Trusted application identity test: PASS, including executable mutation rejection and read-only capability isolation.
- Native AMD64 kernel and application compilation/linking: PASS.
- Multiboot2 validation: PASS.
- Hybrid image packaging: PASS.
- QEMU BIOS: Terminal queries, source/level filters, invalid filter rejection, Log Viewer launch, read-only authorization, initial query, keyword search and refresh: PASS.
- QEMU UEFI: same acceptance cases: PASS.
- Protected production kernel, existing application binaries, hybrid ISO and private deployment ISO: SHA-256 unchanged during isolated acceptance.

Final BIOS evidence: `build/log-development/files-input-vnrsko48/`.
Final UEFI evidence: `build/log-development/files-input-8nisk512/`.

Test entry point: `tests/x86_64/test_log_viewer_qemu.py`.

Periodic refresh, tail-follow and scrollbar interaction are implemented, but the current automated QEMU test does not independently exercise every interaction. Production and private deployment images were deliberately not overwritten.
