# Yuanxiang OS — v0.4 design revision record

Baseline: `Yuanxiang_OS_Song_JadeBi_v0.3_Design_Package.zip` and `Yuanxiang_OS_Song_Design_v0.3.docx` (retrieved from the owner's OneDrive, never overwritten). v0.4 is a separate independent delivery.

**Unchanged from v0.3:** primary `assets/bi-jade.svg`, `bi-ivory.svg`, `bi-ink.svg`, `bi-app-icon.svg`; `prototype/desktop.html`, `prototype/wallpaper.html`; wallpaper/theme/Desktop/Headless preview images. UI English only; exact slogan; Rice Paper / Ink Night tokens; Song painting motif; Desktop optional, Headless first; L0–L4, Service Manager, Ring3 and `.gapp` invariants.

**Changed/new:** `prototype/boot.html` now depicts single whole jade rising and rotating, true-input status hooks and explicit demo-only events; motion section of `assets/design-tokens.json`; `docs/YUANXIANG_OS_DESIGN_v0.4.md` section 3 and acceptance; `docs/ANTCODE_TASKS_v0.4.md` Task D; `docs/BOOT_STATUS_EVENT_CONTRACT_v0.4.md`; regenerated `previews/boot-storyboard.png`, `boot-final.png`, additional Boot keyframe previews; new `Yuanxiang_OS_Song_Design_v0.4.docx`, v0.4 README, preview generator, QA report.

**Removed from current v0.4:** split-sector animation and the five-piece gathering instruction. They remain only in archived v0.3, not in the v0.4 source files.

**Not done:** GraphOS/native source integration, boot telemetry or service readiness wiring, actual kernel/network regression, device and runtime performance verification, production Desktop surface handoff, trademark/licensing verification. Prototype/handoff and all status messages are illustrative until real source audit and adapter integration.
