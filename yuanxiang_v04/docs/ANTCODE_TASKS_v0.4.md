# AntCode implementation instructions — Yuanxiang OS v0.4

Important: implement visual/English-only UI upgrade **without altering the L0–L4 GraphOS foundation**. New visual source: `docs/YUANXIANG_OS_DESIGN_v0.3.md`; editable illustrations: `assets/`, `prototype/`, `previews/`. Treat all examples as proposals until the actual repository is inspected. Work in independent reviewable changes and present test outcomes accurately. Do not auto-run destructive git/disk/firmware operations.

## Task A — read-only inventory (send first)

```text
Read the Yuanxiang OS v0.4 design spec and audit this repository READ ONLY. Do not modify source, install or upgrade dependencies, reset branches, or rename anything. Identify the real bootloader/framebuffer/splash stack, Desktop compositor, wallpaper rendering, themes, login, GUI strings, TTY/serial strings, CLI help, diagnostics, error catalogs, code-owned service banners and packages; report how they are built and tested. Locate L0 hardware/HAL, L1 kernel/syscalls/ABI, L2 service manager/TCP/IP/network/storage, L3 Ring3 and L4 .gapp loader/application contracts. Flag every UI-visible string shared with stable machine schemas or CLI flags. Produce file-by-file change plan and test commands, distinguishing implemented components from missing prerequisites. The only current UI language is English en-US; do not add i18n or translation controls. Wait for approval before making code changes.
```

## Task B — language freeze, English-only UI

```text
After approved audit, move ONLY the user-visible OS-managed GUI, Boot, Headless/TTY, built-in CLI help and diagnostic text to English. Use the exact UI slogan "One Origin, All Things in Motion.". Use "Yuanxiang OS" as the user-visible brand and "Taichu" for the current example codename. Never modify existing machine-readable JSON keys, persisted config keys, command flags, service identifiers, exported symbols, syscalls or app-authored data. No new locale selector, catalogs or runtime localization dependency. New stable message keys may be non-visible placeholders for future work. Provide text inventory and proof no Chinese text is visible in target built-in UI paths; identify anything inaccessible or third-party that cannot be audited.
```

## Task C — Jade Bi standalone mark and static boot

```text
Replace the v0.2 "元" glyph logo with a standalone ancient bi-disc mark using assets/bi-*.svg. Main mark contains no Chinese characters or adjacent explanatory typography. Do not use bullseye/multiple concentric circles or a rotating progress-ring. Export safe raster versions at each supported size and implement a no-GPU/serial/TTY static fallback through the existing boot render path only. Preserve boot failure logs and timely network/services startup. All visible text must be English. Test Boot with no display, fast startup, failed stage and 800×600/1280×720/1920×1080.
```

## Task D — Jade Awakening: complete-bi Boot transition (visual layer only)

**AntCode implementation prompt (copy after Task A/C audit and approval):**

> Verify the existing Boot display path and status sources **read-only**, then implement the v0.4 Jade Awakening presentation *only through a separately approved existing splash/GUI component*. Render a wholly intact jade bi using the unchanged `assets/bi-jade.svg` or its approved raster. Timeline concept: full black 0–500ms; background gently approaches `#171E1B` during 500–1500ms; the entire intact bi translates up by 70px and fades in during 1000–2800ms; rest 2800–3200ms; fade in exact slogan `One Origin, All Things in Motion.` during 3200–4000ms; **only then** begin slow clockwise rotation (30 seconds / turn, constant). Show actual event-driven English initialization messages at the lower screen area. No fragments, assembly, fake percentages or time-driven production status. On **real** readiness, skip any unfinished art and hand control directly to an existing ready Desktop. On failure, stop motion and expose original diagnostics; when Headless/no GPU, use existing English TTY/serial status with zero GUI dependency. Provide `Skip`, reduced-motion/static, ESC diagnostics, renderer failure and early-ready tests. Do not block boot or network/Service Manager. No rework of L0–L4, bootloader, driver, Ring3 ABI or `.gapp`. If no existing status adapter is available, report the missing interface, do **not** fabricate one or change the service manager. The browser `window.YuanxiangBoot` object is only a demonstrator, NOT a known native OS API.

**Required file scope:** `prototype/boot.html`; `assets/design-tokens.json` motion section; Boot-related `previews/`; `docs/YUANXIANG_OS_DESIGN_v0.4.md`, `docs/BOOT_STATUS_EVENT_CONTRACT_v0.4.md`; corresponding Word/README. Preserve `assets/bi-*.svg`, `prototype/desktop.html` and `prototype/wallpaper.html` byte-for-byte from v0.3.

**Acceptance:** report PASS / FAIL / NOT RUN for real-event mapping (status/ready/failure), no synthetic status, no added boot latency, black first frame, single intact ascending bi, stillness and slogan order, 30s rotation, legible status, immediate early-ready handoff, fatal diagnostic priority, no-display/headless, static motion-off and OS architecture regression. Mock button output is visual-only demonstration; it does not count as real integration testing. Submit rollback switch, exact diff, test commands and actual logs without inventing capabilities.

## Task E — Song wallpaper and two themes

```text
Preserve Rice Paper and Ink Night themes, change wallpaper to Song-style ink mountain / misty river / bamboo composition (see prototype/wallpaper.html and previews). Keep layers subtle; slow animations around 45–60 seconds per tiny translation with static fallback and no wallpaper-dependent service. Use English-only controls. Pause when reduced motion, off, high load, low power, lock, remote or fullscreen conditions require. Measure frame time, idle CPU and memory; report actual results with machine configuration. Do not migrate kernel graphics or introduce a heavy browser to implement the mockup.
```

## Task F — Desktop, Headless and architecture regression

```text
Skin existing Desktop UI only where actual APIs/compositor exist; English labels, Song palette, left Dock and accessible keyboard focus. Obtain service information from the existing authorized Service Manager state API; mock service counts are visual placeholders, not data. Headless remains GUI-free and English/ASCII-safe; do not add any Desktop dependency to services. Run baseline build and test existing kernel boot, network/HTTP/TLS, Ring3, .gapp format/loading, Service Manager, CLI, TTY/serial, GUI crash isolation, theme & motion-off and low resolution. Provide exact commands, Pass/Fail/Not Run, impact files, git diff --check, real screenshots/logs (redacted), regression risks and rollback. Stop and request separate approval on any proposed L0–L4 behavior/interface modification.
```

## Submission report format

```text
Stage:
Files modified and intended user-visible behavior:
Stable contracts unchanged (with evidence):
Build/test commands and environment:
Actual results (PASS / FAIL / NOT RUN):
Snapshots/TTY logs:
Rollback plan:
Unknowns/blockers requiring approval:
```
