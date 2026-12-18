# ApplicationManager V1 implementation checklist

## 1. Lifecycle implementation

- [x] Explicit, idempotent initialization of the static registry and instance pool.
- [x] Stable AppId independent of slot index.
- [x] Descriptor validation and duplicate registration rejection.
- [x] Generation-based instance handle validation and slot retirement on generation exhaustion.
- [x] Clear and align private state before on_create.
- [x] Execute on_create before allocating the hidden window.
- [x] Bind the window before on_start.
- [x] Publish the window only after successful application initialization.
- [x] Roll back failed creation through on_destroy and host resource cleanup.
- [x] Activate existing instances without repeating initialization.
- [x] Preserve application state across minimize and restore.
- [x] Dispatch events only to matching instance and window handles.
- [x] Skip ordinary input and rendering for invisible windows.
- [x] Support optional periodic update and close confirmation.
- [x] Defer lifecycle mutations during callbacks.
- [x] Reject lifecycle mutations during drawing.
- [x] Bound pending operation processing per flush.
- [x] Release resources and invalidate handles on close.
- [x] Compile and link into the 32-bit freestanding kernel.
- [ ] Bind the actual WindowManager and AppServices host adapter during GUI integration.
- [ ] Register and migrate the built-in applications during the assigned integration tasks.

## 2. Fixed resource pool test cases

Use a mock ApplicationHost and synthetic descriptors; no real desktop or filesystem required for manager-level tests.

| ID | Test | Expected result |
|---|---|---|
| P01 | Register 16 distinct valid descriptors | All succeed; count is 16 |
| P02 | Register a seventeenth descriptor | CapacityExceeded; existing entries unchanged |
| P03 | Register duplicate AppId | Duplicate; count unchanged |
| P04 | Register zero ID, missing callback or invalid dimensions | InvalidArgument |
| P05 | Register state size 4097 or alignment 32 or 3 | InvalidArgument |
| P06 | Launch all 16 registered applications | Distinct valid instance handles; state buffers do not overlap |
| P07 | Inspect state buffer alignment | All addresses divisible by 16 |
| P08 | Write state, minimize and restore | State unchanged; create/start called once |
| P09 | Close and reopen an application | New generation; old handle rejected; state zeroed |
| P10 | Repeat close on an old handle | InvalidHandle; no duplicate destroy |
| P11 | Inject on_create failure | Destroy once; release resources; no active instance |
| P12 | Inject create_window or on_start failure | Roll back acquired resources; slot reusable |
| P13 | Reject close in on_close_request | Busy; instance remains active |
| P14 | Request close from on_event | Deferred until flush_pending; destroy once |
| P15 | Request lifecycle mutation from on_draw | Busy; instance remains valid |
| P16 | Fill pending queue with distinct requests | Excess request explicitly returns CapacityExceeded |
| P17 | Launch unknown AppId | NotFound; output handle zero |
| P18 | Dispatch event with mismatched window | InvalidHandle; no application callback |
| P19 | Repeatedly open and close at least 100 times | No active instance or resource leak; stale handles rejected |
| P20 | Attempt host rebind while instance active | Busy; original host preserved |

## 3. Integration requirements

GUI integration shall bind ApplicationHost before launch and invoke flush_pending after input dispatch and after update. The adapter is responsible for actual window ownership, clipping, focus transitions, pointer cancellation and file resource reclamation. Host hooks are synchronous. Lifecycle operations deferred from callbacks return acknowledgment, not completion; deferred launch leaves its output handle zero.

Descriptor strings and service tables must remain valid for the lifetime of the manager. Application state is restricted to trivial types with explicit initialization and cleanup. The manager is not a user-mode security boundary.

## 4. Verification status

Kernel compilation, ELF32/i386 static linking and Multiboot validation passed. nm -u produced no unresolved symbols. The mock-host test cases above are specified for focused lifecycle verification and do not imply that they have already been executed.
