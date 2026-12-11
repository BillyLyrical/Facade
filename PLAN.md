# PLAN.md — Move hot-reload / multi-surface plumbing into libfacade-bind

**Goal:** apps keep *policy* (exit when last window closes, ignore crash mid-swap, push vars).  
**Bind owns** *plumbing*: surface list truth, reload gating, “surface ready” notification.

**Out of scope:** `facade/spec/**`, `protocol/**` (spec season — chair-owned).  
**Wire:** no new opcodes required for stages 1–3 (optional stage 5).

---

## Problem (as of countdown.c)

Countdown carries workarounds for bind gaps. They must not be the template for every app.

| App-side hack | Bind gap it papers over |
|---------------|-------------------------|
| `g_surfaces[]` mirror + `adopt_bind_surfaces()` poll | No ready callback; bind list not trusted after user close |
| `g_dead[]` | `CMD_SURFACE_CLOSED` does not drop sid from `b->surfaces[]` |
| `g_reloading` + toggle guard | `on_surface_closed` still fires during reload (only SM `LAST_SURFACE` handler checks `b->reloading`) |
| Clear lists by hand on reload | `facade_bind_reload` + close path leave inconsistent app/bind views |

Also: `facade_bind_reload()` iterates `b->surfaces` while `facade_bind_close_surface()` **mutates** that array (skip / UAF risk). Must snapshot sids first.

---

## Target semantics (systemic)

```
bind surface list = only live, connected-or-connecting surfaces
  OK_SURFACE / auto_connect  → add
  SURFACE_CLOSED (broker)    → remove, then notify (unless reloading)
  facade_bind_close_surface  → remove after send (already does)
  reload start               → set reloading; close all (remove); register
  first OK_SURFACE after reload → clear reloading; notify ready

App callbacks (policy):
  on_surface_ready(sid, reason)   // first connect OR post-reload/swap
  on_surface_closed(...)          // only real closes, never mid-reload
  on_face_crashed / on_disconnected  // unchanged; crash already muted while reloading
```

`facade_bind_surface_count` / `_at` remain the read API for live sids only.

---

## Stages

### Stage 1 — Bind list truth on `SURFACE_CLOSED`

**Files:** `facade/src/bind/bind_recv.c` (CMD_SURFACE_CLOSED / LAST_SURFACE), maybe `bind.c` helper.

1. After parsing reason/remaining/text, **before** app callback:
   - if `b->reloading`: do **not** call `on_surface_closed` (Stage 2 can share this); still `bind_surface_remove` if present (reload already closed — usually already gone).
   - else: `bind_surface_remove(b, sid)` then fire `on_surface_closed` **only if** the sid was known (or always fire for wire fidelity — pick one; recommend: remove if present, always notify — apps that care about unknown sids already filter).
2. **Policy recommendation:** notify only when sid was in the list (avoids ghost closes). Document in `bind.h`.
3. Careful: `bind_surface_remove` frees face_conn + var cache. On close, that is correct (connection is dead). Do not remove on reload *before* OK_SURFACE if var cache must replay — **reload path already closes via `facade_bind_close_surface`**, which already removes + frees cache. Reload var cache: bind currently frees on close; post-reload vars are re-sent by app `push_display`. Acceptable; note in plan if we want cache survive across reload later (not this plan).

**Acceptance:** user X on last window → app sees `surface_count==0` without maintaining `g_dead[]`.

---

### Stage 2 — Suppress `on_surface_closed` while `b->reloading`

**Files:** `bind_recv.c` (SURFACE_CLOSED case), `bind.c` (`facade_bind_reload`).

1. Gate callback: `if (!b->reloading && b->on_surface_closed) …`
2. SM path: existing `bind_sm_on_last_surface` already ignores event when reloading — keep.
3. `facade_bind_reload`:
   - snapshot `uint16_t sids[N]; int n = surface_count;` then close each (fixes mutation bug)
   - `b->reloading = 1` before closes
   - on `facade_bind_register` failure: `b->reloading = 0`
4. Clear `b->reloading` on first successful post-reload surface add (`bind_surface_add` from `auto_connect_face` when `reloading`) **and** fire ready (Stage 3).
5. Optional safety: reload timeout is **not** required if disconnect clears flag; clear `reloading` on disconnect/dead SM.

**Acceptance:** toggle 1↔2 window: no `on_surface_closed` with `USER_CLOSED`/`APP_CLOSE` mid-toggle; no premature exit.

---

### Stage 3 — Ready notification (kill adopt-poll)

**Files:** `bind.h`, `bind_internal.h`, `bind.c`, `bind_recv.c`, `bindings/*`.

1. New callback (name bikeshed: `facade_bind_on_surface_ready` preferred):

```c
typedef void (*facade_surface_ready_fn)(facade_bind_t *b, uint16_t surface_id,
                                        uint8_t reason, void *ud);
FACADE_API int facade_bind_on_surface_ready(facade_bind_t *b,
                                            facade_surface_ready_fn fn, void *ud);
```

2. Fire when:
   - first `OK_SURFACE` after register (initial tree)
   - `OK_SURFACE` after reload/swap/crash respawn (reason from payload if present: `HOT_RELOAD` / `FACE_SWAP` / `FACE_RESTARTED` / `NONE`)
3. Order: add surface to list → clear `reloading` if set → fire ready → (existing var replay stays).
4. **Bindings (same PR or immediate follow-up):** Go `OnSurfaceReady`, Python `on_surface_ready`, Perl `on_surface_ready` — mirror `on_surface_closed` pattern in:
   - `bindings/go/masque.go`
   - `bindings/python/_masque_bind.c`
   - `bindings/perl/lib/Masque/Bind.xs`
5. Public C header is `facade/src/bind/bind.h` (FACADE_API). Do not remove `-fvisibility=hidden`.

**Acceptance:** app can `on_surface_ready` → push vars; no per-poll `adopt_bind_surfaces`.

---

### Stage 4 — Slim countdown to policy

**File:** `apps/countdown/countdown.c` (+ `plan.md` note).

**Delete:**
- `g_surfaces[]`, `g_surface_count`, `g_dead[]`, `g_dead_count`
- `has_surface` / `add_surface` / `remove_surface` / `mark_dead` / `is_dead` / `adopt_bind_surfaces`
- app `g_reloading` (bind owns it)
- toggle-in-reload guard via app flag → optional: expose `facade_bind_is_reloading(b)` **or** ignore toggle until ready callback (simple: set `g_switching` until `on_surface_ready`)

**Keep:**
- `g_two_window`, blueprint file choice
- `reload_blueprint()` → thin wrapper: read file → `facade_bind_reload` → `note(...)`
- `push_display()` iterating `facade_bind_surface_count` / `_at` (or track one active sid from ready)
- `on_surface_closed`: if `remaining==0` → `g_remaining=0` (exit policy)
- `on_face_crashed`: exit unless switch-in-progress (use ready-based flag, not bind internals)
- `note` / `log` var (app-specific)

**Signal `has_surface`:** use `facade_bind_surface_id` / count / `_at` only — no dead list.

**Acceptance:** Phase 1 test regime (1↔2 toggle, X last window) green; countdown line count down; no duplicated SM.

---

### Stage 5 (optional, separate) — True wire reload

Not required to “move plumbing into bind,” but listed so it isn’t confused with Stage 2:

- Prefer broker `CMD_RELOAD_BLUEPRINT` (REPLACING + HIDE) over close+register inside `facade_bind_reload`.
- Requires app-or-admin path already partially in `admin_cmd.c`; bind helper should send that instead of close loop **when** broker supports it for non-admin (HANDOFF: app-or-admin plan).
- Defer until Stages 1–4 green unless Phase 1 still shows flicker.

---

## Test plan

| Gate | Command / action |
|------|------------------|
| Baseline | `make -C test/lifecycle test` → **20/20** (must stay green) |
| Unit-ish | `tools/test.sh` all (parse/i18n/store/blueprint/cache/config + bindings if present) |
| Bind behavior | Manual or small test: register → user close → `surface_count==0` without app dead-list |
| Reload | `tools/demo.sh --countdown` (or squiz/facaded): Toggle View ×5; no mid-close exit; vars reappear |
| Crash mid-reload | Optional: kill face during toggle; app must not exit if still reloading (bind suppresses) |
| Bindings | `go test` / python smoke if APIs added (Stage 3) |
| Demo | `tools/demo.sh` hello still works |

Logs: `$FACADE_HOME/log/countdown.log`, facaded log; clear `~/.facade/log` before runs (AGENTS.md).

---

## Order of work (commits)

1. **bind:** fix `facade_bind_reload` snapshot + suppress `on_surface_closed` when reloading + remove sid on SURFACE_CLOSED (Stages 1–2)  
2. **bind:** `facade_bind_on_surface_ready` + fire sites + `bind.h` docs (Stage 3)  
3. **bindings:** Go/Python/Perl wrappers (Stage 3b)  
4. **countdown:** delete plumbing; policy only (Stage 4)  
5. **docs:** `TEST_REGIME.md` long-term section → “done in bind”; `facade/src/bind/plan.md` + `apps/countdown/plan.md`  
6. Optional Stage 5 separate PR  

Do not touch `facade/spec/**` or `protocol/**`.

---

## Risks / tricky bits (keep in comments)

- **`sm_run` / free order:** never free surface after `sm_run` commits — bind side: `bind_surface_remove` before free is already the pattern; don’t free `ctx` mid-callback.  
- **Sid reuse after reload:** clear `reloading` only after new surface is in the list; do not treat old `SURFACE_CLOSED` as “last window” (Stage 2 suppress).  
- **Var cache:** freed on remove/reload today; ready → app must re-push (countdown `push_display` already does). Document for other apps.  
- **`facade_bind_close_surface` vs broker close:** both must leave list consistent; app-initiated close already removes — SURFACE_CLOSED for same sid may be “unknown” → don’t double-notify (Stage 1).  
- **Multi-language:** C-only first is OK if Stage 3 lands same cycle as countdown uses it — otherwise Go/Python apps still poll-adopt.  
- **Visibility:** new API needs `FACADE_API` or it won’t export.

---

## Definition of done

- [x] lifecycle 20/20  
- [x] countdown has **no** `g_dead` / `adopt_bind_surfaces` / app `g_reloading`  
- [x] `on_surface_ready` exists and is used by countdown  
- [x] `facade_bind_reload` does not mutate-while-iterate  
- [x] mid-reload `on_surface_closed` not delivered  
- [x] `TEST_REGIME.md` + bind/countdown plan.md updated  
- [ ] `tools/demo.sh --countdown` golden path clean  

---

## Non-goals

- Full `CMD_RELOAD_BLUEPRINT` cutover (Stage 5, separate)  
- Spec / widget ID / capability-mask work (`protocol/` — chair)  
- Face-side SM rework  
- Changing V4 broker teardown funnel  
