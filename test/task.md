# Test Status — 2026-07-18

## What's working

- **parse** — all 7 suites pass
- **i18n** — 71/71 pass (was 66/71 — fixed Blueprint-overrides-DB security bug + same-language skip)
- **config** — passes
- **cache** — passes
- **store** — passes (slow, ~15s — SQLite open/close overhead)
- **blueprint** — passes (35/35, fixtures migrated)
- **squiz** — 21/21 pass (lint, parse errors, validate errors, missing files, stylesheets, i18n)
- **squiz rendering** — counter-test blueprint renders in veneer (single Window with Box)
- **Python** — 1 pass, 1 skip (integration skipped when masqued not running)
- **Go** — 3 pass, 1 skip (integration skipped when masqued not running)
- **countdown single-window** — works: Title shows count, Start/Stop/Reset/Toggle buttons work
- **countdown toggle 1→2** — signal received, old surface closed, new blueprint registered

## What's broken

### countdown2.masque (2-window mode) — veneer crashes

**Symptom:** When countdown starts with `countdown2.masque` (2 Windows under App), veneer receives the tree, builds 2 windows, but then exits with "no tree received".

**Veneer log evidence:**
```
[INF] main.c:89: veneer: surface 4 tree done     ← on_done fires
[INF] main.c:89: veneer: surface 4 tree done     ← on_done fires AGAIN
[INF] main.c:311: veneer: rebuilding tree for surface 4  ← idle callback
[INF] widget.c:1343: veneer: built 2 windows      ← SUCCESS
[ERR] main.c:410: no tree received                ← but startup check fails
```

**Likely cause:** Race between `g_idle_add(rebuild_tree)` and the startup wait loop. `on_done` fires during `masque_face_drain()` inside the wait loop, queues `rebuild_tree` via `g_idle_add`. The idle callback fires (builds windows), but the startup loop's check `surfaces[0].tree_ready` may reference a different surface or the check races with the idle callback. The "no tree received" error is at line 410 in `main.c` — the initial wait loop that checks `surface_count > 0 && surfaces[0].tree_ready`.

**Fix approach:** Ensure the startup check uses the correct surface index. After `on_done` fires for surface 4, `surfaces[0]` should have `tree_ready = 1`. But `create_surface` may create the surface at index > 0 if earlier surfaces weren't cleaned up. Need to verify `find_surface()` and `create_surface()` in `on_widget` correctly handle the surface_id mapping.

### countdown toggle 2→1 — veneer crashes on respawn

**Symptom:** Toggle from 2-window to 1-window: countdown closes surface, registers `countdown.masque`, masqued spawns new veneer, veneer crashes receiving single-window tree.

**Likely same root cause** as above — veneer startup race with `on_done` / `rebuild_tree`.

### Title not showing in "Countdown Log" (2-window mode)

**Symptom:** In `countdown2.masque`, the "Countdown Log" window has `Title[ text(Var[bind("count") default("100")]) ]` but the count never appears.

**Likely cause:** `push_display()` sends vars only to `active_surface_idx` (first surface). The "Countdown Log" is the second Window/surface. Vars for `count` and `status` never reach it.

**Fix:** Use `masque_bind_send_var_string_to(surface_id, ...)` to send vars to each surface explicitly. Already partially implemented — need to verify masqued routes per-surface vars correctly.

### `masque_bind_send_var_string()` is a footgun

**Problem:** Two functions that do almost the same thing:
- `masque_bind_send_var_string()` — sends to `active_surface_idx` (single surface)
- `masque_bind_send_var_string_to(surface_id, ...)` — sends to specific surface

The no-surface-id version silently drops vars for all but one surface. A single-window app that later adds a second window will silently lose var updates on the new window. It's easy to forget to migrate to `_to()`.

**Recommendation:** Remove `masque_bind_send_var_string()` (and `_int`, `_float`, `_bool` variants). Force all callers to use `_to()` with an explicit surface_id. This makes multi-surface the default path and prevents the footgun.

## Rebuilt with IPC fix

All binaries rebuilt with the event pipe fix (`event_write` passes pointer value through pipe, not struct data). Affected: libipc.a, libmasque-face.so, libmasque-bind.so, masqued, veneer, squiz, groucho, countdown.
