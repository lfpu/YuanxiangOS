# YuanxiangOS v0.4 — Jade Awakening / Song Aesthetic

**Independent v0.4 editable design package; v0.3 is preserved and not overwritten.** Entire v0.3 visual family is retained, with only the Boot concept replaced. This is a design concept, **not** an implemented OS boot path.

## Identity and UI

- Existing complete jade bi mark with its original v0.3 asymmetrical incisions; no Chinese “元” glyph or adjacent Logo text.
- Song-inspired understated visual style. English-only (`en-US`) user-visible UI with exact slogan: **One Origin, All Things in Motion.**
- Original Rice Paper (`#EFE9DC`) and Ink Night (`#171E1B`) themes, Song mountains, mist, bamboo animated wallpaper, Desktop windows and Dock.
- Server-first / GUI-optional. Headless uses real English console status, **never depends on animation**. L0–L4 and `.gapp` are fully out of change scope.

## Boot — Jade Awakening

Black 0–0.5s → faint background 0.5–1.5s → whole jade bi rises/fades in 1.0–2.8s → stillness 2.8–3.2s → English slogan fades 3.2–4.0s → gentle clockwise rotation after 4.0s (30s/turn) → real-event-driven status on lower edge → hand off **as soon as actual system ready and Desktop surface available**. These are only visual references; must **not slow boot**. On failure, diagnostics take priority; on Headless/no display, use existing console.

`prototype/boot.html` is an **offline browser visual demo**. Open it directly or serve the project root locally. No status changes occur automatically: inject `window.YuanxiangBoot.setStatus({message:'Preparing network interfaces...',level:'info'})`, `ready()`, or `fail({message:'...'})`. The demo buttons are explicitly simulated and show a local placeholder Desktop, not real OS readiness.

## Package map

- `YuanxiangOS_Song_Design_v0.4.docx` — illustrated full design guide and updated Boot storyboard.
- `docs/YUANXIANGOS_DESIGN_v0.4.md` — full editable specification including Desktop, Wallpaper, Headless and L0–L4 boundaries.
- `docs/ANTCODE_TASKS_v0.4.md` — AntCode staged prompts, including rewritten Task D and verification responsibilities.
- `docs/BOOT_STATUS_EVENT_CONTRACT_v0.4.md` — proposed, **unverified** native presentation adapter semantics and browser-only prototype interface.
- `docs/CHANGELOG_v0.4.md` — precise preservation, changes and limitations.
- `assets/design-tokens.json` — v0.4 values with source theme palette intact; `assets/bi-*.svg` — retained editable marks from v0.3.
- `prototype/{boot,desktop,wallpaper}.html` — Boot visual demo and unchanged Desktop/wallpaper prototypes.
- `previews/boot-*.png` — detailed storyboard, final composition and keyframes. Other images: unchanged v0.3 Desktop, wallpaper, Headless and Logo variants.
- `tools/generate_boot_previews.py` — deterministic editable PNG storyboard/keyframe generator. `docs/QA_v0.4.md` — actual package QA, clear NOT RUN results for native integration.

## Integration disclaimer

No source code of YuanxiangOS has been touched; no new kernel UI, Service Manager API, browser requirement, boot delay, i18n engine, graphics driver or .gapp change is authorized by this design. Audit the actual repo before implementation. Demo counts/text and status events are not a verified system interface. See `docs/BOOT_STATUS_EVENT_CONTRACT_v0.4.md`.
