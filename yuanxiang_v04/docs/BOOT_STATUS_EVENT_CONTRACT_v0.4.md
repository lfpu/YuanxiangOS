# Jade Awakening v0.4 — Boot state presentation contract (proposal)

This is a **nonbinding design proposal**, not a YuanxiangOS API definition. AntCode must inspect the real repo to identify an authorized, existing status source; do not modify kernel, L2 Service Manager or boot internals to satisfy a demo.

## Presentation events

An approved read-only adapter may present the following logical events to a GUI/splash consumer. Exact names and IPC mechanism must be mapped after audit.

| Logical event | Minimal presentation fields | Behavior |
| --- | --- | --- |
| `status` | English human-readable `message` (max 350 characters); `level`: info / warning | Replace prior bottom status; no synthetic percentage. |
| `failure` | English `message`; original diagnostic/error id stays in console/log | Freeze decoration, show error, keep TTY/serial usable; never handoff on failure. |
| `ready` | Verified system-ready indicator from existing boot/service orchestration | Skip decorative timeline, stop rotation, hand off to Desktop **only if an actual Desktop surface exists**; otherwise use current console path. |
| `display-unavailable` | No new event required | No GUI initialization; existing serial/TTY remains authoritative. |

Rules: event order can be early, late, skipped or repeated; invalid/malformed status is ignored in prototype. A ready event is never synthesized from animation completion, a timer, a rotating emblem, a loaded font or a simulated demo status. Ready semantics (which services are required and whether user session can start) must be audited, not assumed. Capture/transport must not leak secrets in rendered text and must preserve the existing source's error code and original diagnostic destination. Real failures should remain visible until an operator acts.

## HTML-only interface

`window.YuanxiangBoot.setStatus({message: '...', level:'info'|'warning'})` publishes a **supplied** event; `window.YuanxiangBoot.ready()` triggers the demo handoff; `window.YuanxiangBoot.fail({message:'...'})` cancels the animation; `window.YuanxiangBoot.skip()` displays a static bi. The HTML additionally accepts `window.dispatchEvent(new CustomEvent('yuanxiang:boot-status', {detail: {type:'status', message:'...'}}))`; `type:'ready'` and `type:'failure'` are available.

All functions are browser simulation hooks, not claims of current YuanxiangOS native APIs. The optional **Demo sequence (simulated)** button schedules clearly labeled fictional UI messages solely to show typography and layout. Without interaction, the page waits for provided events and **never transitions to Ready automatically**. `Demo ready → Desktop` uses a static local Desktop handoff placeholder, not a real Desktop lifecycle. Production handling must use the real display-ready signal and avoid any timer-based delay.

## Required field and failure tests

- A real ready signal before 500 ms must not wait for the 4 s reveal.
- Error at any point, including while rising, interrupts decorative motion and preserves original text console diagnostics.
- Missing display and Headless boot with zero GUI dependencies; no network service should wait for wallpaper/animation.
- Motion-off/low power are static, no rotation; `Skip` never asserts ready.
- Slow/hung service does not cause a scheduled fake success; status remains truthful.
- Test original Service Manager/Ring3/network/`.gapp` regression in target repo; mark all **NOT RUN** in this illustration-only design package.
