# YuanxiangOS v0.4 — Song Aesthetic / Jade Bi Design System

Status: visual and engineering design proposal, 2026-12-30. This incorporates v0.4 visual direction and replaces its Boot gathering concept, not the existing system architecture. Target implementers: YuanxiangOS/YuanxiangOS contributors and AntCode. No YuanxiangOS source code has been changed by this package. Browser prototypes are not native OS components.

## 1. Design decisions

| Area | Binding v0.4 direction | Not changed |
| --- | --- | --- |
| Language | **English only, `en-US`** across Desktop, Boot, settings, login, diagnostics, CLI help, headless banners, errors, system UI and public-facing documentation examples. **No language selector or locale switching now.** | Stable identifiers, command flags, machine-readable API fields, on-disk data and user files are not translated or renamed. |
| Name | UI brand **YuanxiangOS**. The Chinese name **元象 OS** is retained as historical meaning in design documents only. | The version codename pool (Taichu, etc.), product identity and existing compatibility ids. |
| Logo | **Ancient Chinese jade bi (璧)**, a *single* broad annular disc with a central opening and a few asymmetric carved marks. No `元` character, no type next to the mark. | Meaning of “one foundation / multiple manifestations.” |
| Slogan | **One Origin, All Things in Motion.** (approved proposed UI translation of 「一元为基，万象运行」). Use exactly this sentence, capitalization and punctuation throughout the new UI. | Chinese source philosophical statement is preserved in spec only, not shipped as visible UI text. |
| Themes | Rice Paper (light) and Ink Night (dark), celadon accents and restrained cinnabar seals. | Two-theme structure, accessibility goals, server-first priority. |
| Wallpaper | Slow Song-dynasty-inspired ink mountain / river / bamboo landscape, no orbit lines, concentric tech circles, neon gradients, particles or “AI” effects. | Desktop is optional, wallpaper can be fully disabled. |

### English-only scope and future support

Current UI locale `en-US` is the only locale. All visible runtime text, boot diagnostics, system prompts, menu and settings labels, help/error strings, sample system data names and slogans must be in English. No Chinese glyph is required for **current runtime interface rendering**; that reduces boot font footprint. Documents may describe Chinese concepts and historical source terms. English is a presentation-layer choice, not a change in ABI, packet formats or app package metadata. Where it is low-risk, give newly created UI strings stable message IDs (e.g. `boot.slogan`, `desktop.services.running`), but **do not** add translation catalogs, multi-language workflows, locale controls, i18n libraries or another language now. Future localisation is a separate project with compatibility review.

Keep numeric parsing, JSON keys, CLI command syntax and error code symbols invariant and ASCII-safe. Date/time format may be fixed for English display, but internal timestamp/storage, network protocol, timezone and locale-sensitive user data semantics must not be changed. Check current existing apps before renaming any app-owned strings; avoid overwriting user-authored content.

## 2. Jade-bi logo system

The emblem directly references the ancient Chinese *bi*, a ritual disc of jade with a central hole. The “one” means the coherent kernel/foundation, while the open central aperture stands for an operating space in which many services run. The mark uses **one continuous annular mass with a deliberate central hole**, not a bullseye, multi-ring target, loading spinner, radar glyph, or Chinese character. Natural unevenness and four shallow irregular chisel/incision traces suggest carved jade without pretending to be an archaeological replica.

Primary assets `assets/bi-jade.svg` / `bi-ivory.svg` / `bi-ink.svg` are standalone symbols. `assets/bi-app-icon.svg` is a separate rounded-square container, only for launcher/app icon. No product name or caption sits immediately beside primary boot or standalone logo. Maintain optical centering, central aperture min 18% of mark diameter, outside clear space min 10% of viewBox, strong silhouette at 24/32/64/256px, no animated “spinner” interpretation, no gradient/gold glass. The conceptual asset is original visual work, but brand-trademark exclusivity and historical provenance have not been validated.

## 3. Boot Animation — Jade Awakening (v0.4)

The **same complete v0.3 jade bi symbol** from `assets/bi-jade.svg` rises gently from below the central stage while the field brightens from absolute black. It **never splits**, does not assemble, glow, pulse, or change shape. Once stationary the exact English slogan “One Origin, All Things in Motion.” appears below it; only after the slogan reveal begins its completion does the disc turn clockwise at a restrained constant rate (~30 s per 360° rotation). These are separate transforms: motion of the whole logo, then the whole-logo spin.

| Stage | Reference time | Visual and interaction |
| --- | --- | --- |
| Silence | 0–500 ms | Full black `#000000`; no logo, text or status. |
| Awakening | 500–1500 ms | Quiet ink background gradually reaches `#171E1B` and faint Song wash. |
| Jade Rising | 1000–2800 ms | Single, complete bi fades from opacity 0 to 1 and translates from y=+70 px to y=0 with no scale, bounce or rotation. |
| Stillness | 2800–3200 ms | Whole bi is stationary at visual center. |
| Slogan Reveal | 3200–4000 ms | Warm-white Georgia-like serif slogan fades in below bi. |
| All Things in Motion | from 4000 ms | Complete jade bi rotates clockwise at constant speed, one turn per 30 s; no loading spinner semantics. |
| Boot Status | as real events arrive | One readable, bottom-centered English system-state message, including warning/error states. Stage visibility begins after initial reveal, but status may interrupt earlier to show a critical error. |
| Ready/Handoff | **on real ready event** | Stop decorative motion. If Desktop is available, crossfade to existing Desktop with no boot-path wait; if Headless, continue on text console. |

**Timing is purely visual, not a delay contract.** A real ready signal at 100 ms may bypass the entire sequence. System services never wait for splash; do not report fake counts, percentages, or schedule arbitrary success using a timer. There is **no verified YuanxiangOS event interface yet**. AntCode must audit the existing event source and define a minimally scoped, read-only presentation adapter. `prototype/boot.html` exposes a generic `YuanxiangBoot.setStatus(...)`, `ready(...)`, `fail(...)`, `skip()` interface, and accepts `yuanxiang:boot-status` DOM events for front-end wiring; **these browser APIs are a prototype contract, not an existing OS API**. The “Demo sequence” button is explicitly simulated and cannot be treated as a real boot result. See `docs/BOOT_STATUS_EVENT_CONTRACT_v0.4.md`.

**Error priority:** diagnostics override ornamentation immediately, cancel spin and display the original error. When graphics are absent, blocked or unavailable, write real English status/error output to existing serial/TTY channels; never add a graphics dependency. The static/reduced-motion branch shows the complete bi/slogan without rise/rotation, and must not block readiness. `Skip animation` bypasses visual timing, not the boot-state machine. Headless has **no** dependency on Boot HTML, wallpaper, Desktop or compositor. Decorative state must never be used as a service health signal.

**Rendering and QA:** browser visual prototype is not the native boot implementation. Reuse existing splash/framebuffer infrastructure only after auditing it. Test 800×600, 1280×720 and 1920×1080, no display, fast ready, slow ready, error mid-reveal, ESC/diagnostic escape, low power and motion-off. Record actual boots, CPU/memory, service startup latency, accessible status text and rollback; mark absent real hardware testing NOT RUN. Do not silently add GPU drivers or an animation runtime.

Files: `prototype/boot.html`, `assets/design-tokens.json`, `previews/boot-storyboard.png`, `previews/boot-final.png` and `previews/boot-*.png`, plus `tools/generate_boot_previews.py`.

## 4. Song-style dynamic wallpaper — landscape, ink mist and bamboo

Separate animated wallpaper `prototype/wallpaper.html`; the same visual discipline is reflected in `prototype/desktop.html` and both themed previews. The visual references Song monochrome landscape painting: distant soft mountains, layered banks, horizontal river/ink ripples, single bamboo cluster at the edge and large negative space (do not mimic a specific copyrighted artwork). Avoid literal UI filigree or traditional wallpaper tiling. The wallpaper is decorative, never a status indicator.

**Three slow motions (non-overlapping layers):** distant mountain wash drifts ~1–2% frame width over 45–60 seconds; nearer mist ridge moves in opposite slow direction; river line drifts by ≤1% over ~55 seconds. Bamboo largely stays still to maintain composure. Low contrast against both themes, not enough parallax to compete with content. Prefer transforms over redrawing full-screen frames; static fallback always available. Existing v0.2 budget suggestion (10–15 fps max for idle decoration) is *not measured*; implementation must profile CPU/RAM/GPU and stop motion when session is remote, high-load, on battery/low-power, window maximized, out of focus, locked, or `reduced-motion` enabled. The wallpaper cannot be a prerequisite of any system service.

## 5. Desktop, windows and dock

Both themes retain a 44px top bar, 76px left Dock rail, 46px window titlebar, 8px grid, 14px window radius, low chroma panels and faint lines. `Rice Paper` background `#EFE9DC`; `Ink Night` background `#171E1B`. Text in the UI and icons use English-only descriptions: `Workspace`, `Services`, `Files`, `Terminal`, `System Overview`, `Runtime Summary`, `Settings`. Product name `YuanxiangOS`. Keep a calm Georgia-like serif for titles and system-ui sans-serif for controls, plus fixed monospace for terminal. Cinnabar is an interaction signal, not the entire palette. Dock selected tile may display the bi emblem on a seal tile; all other icons should be coherent simple shapes and labelled accessibly. All examples with counts (`12`, `0`, `42 days`) are mock data; production UI must request actual state through the existing protected API.

Use keyboard navigation, visible focus rings, sufficient text contrast, motion on/off and two-theme accessibility checks. GUI transition 150–180ms and Dock ~140ms are **design targets** requiring measurements. Theme settings are purely graphical user preferences; no underlying scheduling/storage/network semantics change. Keep Web Console in its separate authorized service where available.

## 6. Headless and CLI

Headless starts and recovers without Desktop, wallpaper, window manager or splash. Visible banner and console messages are English only, preferably ASCII-safe for serial and remote pipes:

```text
YuanxiangOS 0.1.0-dev (Taichu)
One Origin, All Things in Motion.
login:
```

For automation or boot failure, banner may be suppressed and structured status emitted separately. `previews/headless-english.png` is a **visual sample**. The illustrated `system status`/`services list` commands are placeholder strings, not verified existing commands; AntCode must inspect the real CLI before choosing them. Avoid adding ANSI decorations by default; preserve existing machine output, JSON fields, error codes, shell contracts and auth. Network remote management remains opt-in, secured by existing authentication/TLS/authorization where implemented; no unauthorized new listener.

## 7. Architectural and compatibility boundary

This is a *design-system/optional GUI/splash* change. Absolutely preserve all existing semantics and interfaces unless separately approved:

- **L0 hardware:** CPU/architecture, device support, HAL, drivers, boot firmware contracts.
- **L1 kernel:** scheduler, memory management, system calls, ABI, kernel isolation, boot guarantees.
- **L2 services:** Service Manager, network/TCP/IP, HTTP/TLS, storage, security, access control and logs.
- **L3 runtime:** Ring3 execution, process isolation, loaders, native runtime and service APIs.
- **L4 applications:** `.gapp` package format and loader compatibility, file associations, user apps, persisted configuration and application protocols.
- **L5 optional presentation:** only approved user-visible brand strings, themes, icons, wallpaper, Desktop Shell and boot presentation, plus English-only strings on existing user-facing interfaces.

No global rename of `yuanxiangos` in internal ids, syscall symbols, file extensions, disk layouts, CLI flags, JSON keys, service identifiers or ABI. No change in bootloader, service-ordering semantics or desktop/headless service dependency graph. If user-visible string moves cross these boundaries, stop, report risk and request explicit architectural review. Ensure GUI crashes leave Ring3 Web processes, networking and logs available. Preserve real source and tests in the repo as authority; do not report unverified interfaces as implemented.

## 8. Token and asset mapping

- `assets/bi-{jade,ivory,ink}.svg` — standalone Jade Bi mark with no text.
- `assets/bi-app-icon.svg` — launcher tile only.
- `assets/design-tokens.json` — **English-only** runtime profile, approved slogan and two themes.
- `prototype/boot.html` — complete jade bi rise, stillness, English slogan, slow rotation, event-driven boot status, replay/skip, ready-to-Desktop demo handoff.
- `prototype/wallpaper.html` — standalone Song-themed motion for Rice Paper/Ink Night, pause and theme toggle.
- `prototype/desktop.html` — English-only Desktop shell example with toggles; hardcoded numbers are demonstration only.
- `previews/*.png` — final Boot, Boot storyboard, Desktop themes, bare wallpapers, Headless.
- `docs/ANTCODE_TASKS_v0.4.md` — read-only audit then incremental implementation stages.

## 9. Acceptance & unresolved validation

1. English-only screenshot/TTY review: no Chinese characters visible in runtime; all fixed UI strings match the approved English labels. Future i18n placeholders may exist internally only if they add no runtime dependency.
2. Logo check: no `元` shape or outer decorative ring/target; jade bi single annulus recognisable at small sizes; center aperture visible; correct final boot logo.
3. Motion check: black → ink brightening → entire disc rises/fades → stillness → exact slogan → 30 s clockwise rotation; verified state event → Desktop handoff; reduced/off/no GPU/ESC/failure fallbacks and zero artificial boot delay.
4. Wallpaper: Song layers (mountains, mist/river, bamboo) and both themes with pause/off/low-power; profile real CPU/RAM/FPS, do not assert compliance without tests.
5. Desktop: data fetched through real authorized APIs; high contrast, keyboard, focus, event and GUI crash recovery tested.
6. Compatibility: baseline build and .gapp, Ring3 HTTP/TLS, Service Manager, network and kernel regression tests unchanged, paths and persistent ids unchanged. Record Pass/Fail/Not Run for each supported environment.

Unresolved until real source check: boot graphics stack, hardware/ABI contracts, feasibility of full-disc alpha/translate and event-driven boot status mapping, currently supported management CLI, font licensing, symbol uniqueness/trademark, accessibility contrast and actual power/performance. The visual prototypes and target timings are **not claims of implementation**.

## 10. v0.4 preservation and traceability

This is a **new, standalone v0.4 copy** of v0.3 with Boot resources revised. The source v0.3 package and Word guide remain untouched. `assets/bi-jade.svg`, `assets/bi-ivory.svg`, `assets/bi-ink.svg`, `assets/bi-app-icon.svg`, `prototype/desktop.html`, `prototype/wallpaper.html`, both Desktop/theme previews and Headless preview are exact v0.3 copies (see `docs/CHANGELOG_v0.4.md`). Architecture L0–L4, `.gapp` and runtime ABI remain out of scope. The sample UI screenshots do not represent a running or modified YuanxiangOS kernel.
