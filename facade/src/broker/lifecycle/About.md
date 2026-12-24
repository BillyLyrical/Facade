# lifecycle/ — surface lifecycle map (as-is)

**Phase 0 ground truth.** This file describes how close, reload, face-swap, and
crash paths work in Facade. Target design and status live in
`facade/doc/states.md`.

When code and this file disagree, **the code is wrong or this file is stale** —
fix one of them in the same change. The `SM:` transition logs are the runtime
source of truth for state; this file is the narrative map.

---

## Why this directory exists (soon)

Close/reload/swap logic is currently scattered across `session.c`,
`face_handlers.c`, `face_swap.c`, `facaded.c` (poll), and `admin_cmd.c`. Phase 1+
moves that into `lifecycle/` (this directory): one teardown funnel, real SM
handlers, replace/cutover, crash recovery. Until those files land, this `About.md`
is the only resident — and the contract for what must land here.

---

## Objects (shared vocabulary)

| Object | Where | Identity |
|---|---|---|
| **Session** | one app connection (`facade_session_t`) | `session.id`; `app_handle`, `app_pid` |
| **Surface** | one window / one tree (`facade_surface_t`) | `surface.id` (wire `u8`, see limits) |
| **Face process** | renderer process (`facade_face_t`) | `face_type`, `face_pid`, `face_handle`, `face_uri` |
| **Face ref_count** | how many surfaces use that face process | `facade_face_t.ref_count` |

Surfaces hang off a session (`session.surfaces[]`). A face process can serve
many surfaces across sessions.

**Wire limit:** header carries `surface:u8` but `next_surface_id` is `uint16`
and is cast to `uint8_t` on send (`session.c`, `msg_begin(..., (uint8_t)surf->id)`).
Treat **≤255 live surface ids** as a hard protocol limit until a separate
widening change.

---

## facaded surface SM (as implemented)

Table: `session.c` `surface_sm_table[6][SURFACE_EV_COUNT]`.
States: `facaded.h` `surface_state_t`.

```
INIT ──REGISTER───────────────────────► WAITING_FACE
WAITING_FACE ──FACE_HELLO─────────────► WAITING_READY
WAITING_FACE|WAITING_READY ──DISCONNECT► DEAD
WAITING_READY ──FACE_READY────────────► RUNNING
RUNNING ──FACE_CLOSE──────────────────► CLOSING
RUNNING ──APP_QUIT────────────────────► DEAD
RUNNING ──FACE_DISCONNECT─────────────► WAITING_FACE   ← table says this
CLOSING ──APP_QUIT────────────────────► DEAD
CLOSING ──APP_REGISTER────────────────► WAITING_READY  ← table says this
CLOSING ──TIMEOUT─────────────────────► DEAD
CLOSING ──FACE_DISCONNECT─────────────► DEAD
```

**As of Phase 2:** SM handlers in `lifecycle/surface_sm.c` own effects
(see “Phase 2 (landed)” below). The historical pattern was no-op handlers
with work *before* `sm_run` — do not reintroduce that.

---

## Three close paths (as implemented)

There is no single teardown entry. Three callers implement overlapping logic.

### Path A — user / face-initiated close

Trigger: face sends `CMD_CLOSE` (`facaded_handle_face_close`, `face_handlers.c`).

```
face (user X in veneer/etc)
  │  CMD_CLOSE (surface_id)          — no reason code
  ▼
facaded: FACE_CLOSE handler
  │  sm_run(FACE_CLOSE) → CLOSING
  │  close_deadline = now + 5s       — hardcoded
  │  count running+CLOSING siblings → running
  │  CMD_LAST_SURFACE(surface_id, running) → app
  ▼
app (bind)
  │  on_last_surface callback (optional)
  │  typically: facade_bind_quit()  OR  facade_bind_register()
  ▼
facaded
  ├─ CMD_QUIT / app disconnect  → CLOSING paths in handle_quit / handle_disconnect
  │     send CMD_CLOSE_ACK to face; ref_count--; maybe kill_deadline
  │     surface_free; session_free when done
  └─ timeout (facaded_poll, close_deadline)
        send CMD_CLOSE_ACK; ref_count--; kill_deadline; sm_run(TIMEOUT); surface_free
```

If app answers `REGISTER` during CLOSING, table allows `CLOSING → WAITING_READY`
but the REGISTER handler allocates a **new** surface — it does not reuse the
CLOSING slot. The CLOSING slot is left to timeout/quit. **As-is hazard.**

Face side (`face_cmd.c`): `CMD_CLOSE` → `on_close` (all surfaces in the handler
loop — process-level, not per-surface SM) and `FACE_SM_CLOSING`; `CMD_CLOSE_ACK`
→ `on_close_ack` and `FACE_SM_DEAD` on the **connection** SM.

**Meaning of `on_close` today:** “tree being torn down / replaced” — see
`face/plan.md`. It is **not** uniquely “user closed”.

### Path B — app quit / app disconnect

`facaded_handle_quit` and `facaded_handle_disconnect` (`session.c`) are
near-duplicates. For each non-DEAD surface:

```
if state == CLOSING:
    send CMD_CLOSE_ACK to face
else:
    send CMD_CLOSE to face          — force face to drop tree
ref_count--
if ref_count == 0: kill_deadline = now + 20s
sm_run(APP_QUIT); surface_free
session_free
```

No reason codes. Quit and crash are indistinguishable to the face except by
log lines. App disconnect during CLOSING ACKs; otherwise it emits `CMD_CLOSE`.

### Path C — app (or admin) close_surface

`facaded_handle_close_surface` (`session.c`) and admin
`handle_close_surface` (`admin_cmd.c` `CMD_ADMIN_CLOSE_SURFACE`):

```
send CMD_CLOSE to face
ref_count--; maybe kill_deadline / SIGTERM+zero (admin path can SIGTERM immediately!)
surface_free                    — NO CLOSING state, NO LAST_SURFACE, NO grace
```

Admin path additionally sends `CMD_FACE_CRASHED` to the app (misleading name —
surface was closed) and can `SIGTERM` the face if `ref_count==0`.
App path frees the surface with no app-facing notice.

---

## Reload path (as implemented)

`admin_cmd.c` `handle_reload_blueprint` (`CMD_RELOAD_BLUEPRINT`):

```
for each RUNNING surface (optional app_identity filter):
    resolve_and_send_surface(surf, face)   — re-emit tree in place
```

- **No hide-first.** Old widgets are overwritten by `CMD_NEW_SURFACE` on the same face.
- **No REPLACING state.** Surface stays `RUNNING` throughout.
- **No `OK_SURFACE` to app.** App’s face URI is unchanged.
- Bind may see traffic on the same connection; `bind_sm_on_last_surface` has a
  “during reload, ignoring” guard (`bind_recv.c`) for `LAST_SURFACE` noise.

## Face-swap path (as implemented)

`face_swap.c` `session_switch_face` (`CMD_SWITCH_FACE`):

```
for each RUNNING surface whose face_type != new_face_type:
    switch_face_type = strdup(new)
    if new face has a live process (ref_count > 0):
        point surface at existing face; ref_count++; resolve_and_send_surface
    else:
        spawn new face process (face_find skips idle+kill_pending leftovers)
    old face: ref_count--; if 0 → kill_deadline = now + 20s
```

- **One process per face type while it has users.** Idle faces pending kill are
  torn-down session leftovers — never attach a new surface to them; spawn fresh.

- **No hide-first / no HIDDEN_REPLACING.** New tree is sent to the new face
  while the old face may still show the old window until its 20s kill.
- **`switch_face_type` is overloaded:** it marks “swap in progress” so
  `FACE_READY` handler knows to send `OK_SURFACE` (new URI) to the app
  (`face_handlers.c` `facaded_handle_face_ready`). The same field is abused as a
  respawn hint on face crash (below).
- App bind reconnects on `OK_SURFACE` and **replays var cache** (`bind_recv.c`).

---

## Crash / disconnect paths (as implemented)

### App crash / disconnect

`facaded_handle_disconnect` — same as Path B with no reason. If a surface was
CLOSING, face still gets `CMD_CLOSE_ACK`.

### Face process crash

`facaded_handle_face_disconnect` (`face_handlers.c`):

```
zero face entry FIRST (avoid respawn loop — known tricky spot, see comments)
for each surface on that face:
    if CLOSING: mark dead (no respawn)
    if RUNNING: switch_face_type = crash_face_type; sm_run(DISCONNECT);
                face_idx = UINT32_MAX; facade_spawn_face(...)   ← respawn
                on spawn fail: CMD_FACE_CRASHED to app; mark dead
    else: mark dead
```

On respawn, `FACE_HELLO` → `resolve_and_send_surface` → `FACE_READY` →
if `switch_face_type` set: `OK_SURFACE(uri)` to app (no reason field).

**Tricky (do not “simplify” without reading the comment in
`facaded_handle_face_disconnect`):** the stale face entry must be cleared
before `facade_spawn_face` / `face_find`, or the new face is immediately zeroed
and the daemon respawns forever.

---

## Timers (as implemented)

| Timer | Owner | Value | Fires | Action |
|---|---|---|---|---|
| `close_deadline` | `facade_surface_t` | `now+5` (hardcoded, `face_handlers.c`) | `facaded_poll` | `CMD_CLOSE_ACK`, ref_count--, `kill_deadline`, `sm_run(TIMEOUT)` |
| `kill_deadline` | `facade_face_t` | `now+20` (several sites) | `facaded_poll` | `SIGKILL` face pid, zero entry |

**Log lie:** several sites log “cleanup in 3s” but set `+20`. Trust the value,
not the string, until Phase 6.

Not configurable (`close_grace_ms` / `face_kill_ms` do not exist yet).

Face reuse on REGISTER cancels `kill_deadline` (`session.c`).

---

## Wire commands involved (as-is)

| Cmd | Role |
|---|---|
| `CMD_CLOSE` (0x31) | face→facaded close request; facaded→face “drop tree” (same opcode, both directions, **no reason**) |
| `CMD_CLOSE_ACK` (0x32) | facaded→face: destroy / exit confirmed |
| `CMD_LAST_SURFACE` (0x33) | facaded→app: `surface_id`, `u32 running` |
| `CMD_SURFACE_GONE` (0x34) | defined in `wire.h` — **not used** on these paths |
| `CMD_REGISTER` (0x35) | app→facaded new surface (also the “hot reload” reply while CLOSING) |
| `CMD_NEW_SURFACE` (0x30) | facaded→face: tree (first, reload, swap, respawn) |
| `CMD_OK_SURFACE` (0x13) | facaded→app: `face_uri` only (**no reason**) |
| `CMD_FACE_READY` (0x21) | face→facaded |
| `CMD_FACE_CRASHED` (0x25) | facaded→app: face dead (also misused by admin close) |
| `CMD_QUIT` (0x01) | app→facaded |
| `CMD_RELOAD_BLUEPRINT` (0x53) | admin→facaded |
| `CMD_SWITCH_FACE` (0x52) | admin→facaded |
| `CMD_ADMIN_CLOSE_SURFACE` (0x54) | admin→facaded |

No `REASON_*`, `CMD_SURFACE_CLOSED`, reopen prompt, or `CMD_HIDE_SURFACE`.

---

## Face lib SM (as-is)

Connection-level, **not** per-surface (`face_internal.h` `facade_face_client.sm`):

```
DEAD → WAITING (INIT) → READY (FACE_READY) → RENDERING (NEW_SURFACE)
RENDERING → CLOSING (CMD_CLOSE) → DEAD (CMD_CLOSE_ACK)
CLOSING + NEW_SURFACE → RENDERING   (hot reload while closing)
```

Per-surface data exists (`face_surface_t`: bindings, vars) but **no per-surface
lifecycle state**. `on_close` / `on_close_ack` fire per surface id in command
handlers (`face_cmd.c`) while the SM advances once per connection event.

---

## Bind lib SM (as-is)

```
DEAD → WAITING_HELLO → WAITING_READY → RUNNING
RUNNING + LAST_SURFACE → RUNNING     (self)
RUNNING + OK_SURFACE   → RUNNING     (reconnect + var_cache_replay)
RUNNING + FACE_CRASHED → CRASHED
```

Var cache is **per-surface on the bind side** (`bind.c`
`bind_var_cache_update/replay/free`). Reconnect/replace/respawn replay that
cache to the new face connection. Facaded does **not** own vars.

---

## Where it hurts (why we are migrating)

1. **Three close implementations** disagree (grace, notices, destroy order).
2. **SM is cosmetic** — races live in the imperative gaps (`sm_set_state`, work
   before `sm_run`).
3. **No reason codes** — face/app cannot tell user-close from crash from reload.
4. **Reload/swap are not cutover** — no hide-first; swap can show two windows
   briefly; `switch_face_type` is a multi-purpose flag.
5. **Face SM is the wrong scope** — process-level, but the product needs
   per-surface hide/prompt/destroy.
6. **Admin close** SIGTERMs faces and notifies the app with `FACE_CRASHED`.
7. **CLOSING + REGISTER** is underspecified (new surface vs reuse).
8. **Timers hardcoded**; logs disagree with values.

These are the invariants Phase 1+ must establish (see `facade/doc/states.md`).

---

## Planned residency (do not implement here yet)

| Future file | Will own |
|---|---|
| `surface_sm.c` | table + **real** handlers |
| `close.c` | close, grace, reopen prompt |
| `replace.c` | reload + face-swap cutover |
| `crash.c` | app/face disconnect recovery |
| `effects.c` | send / hide / destroy / spawn / timer helpers |

Until those exist, `session.c` / `face_handlers.c` / `face_swap.c` / `facaded.c`
/ `admin_cmd.c` remain the implementation — and this file must track them.

---

## Phase 1 (landed): unified teardown funnel

`teardown.c` / `teardown.h` now own every path that takes a surface (or a
session) to DEAD:

| Cause | Old home | Face message | SM event |
|---|---|---|---|
| `TEARDOWN_APP_QUIT` | `facaded_handle_quit` | CLOSE if live, CLOSE_ACK if CLOSING | `APP_QUIT` |
| `TEARDOWN_APP_DISCONNECT` | `facaded_handle_disconnect` | same | `APP_QUIT` |
| `TEARDOWN_APP_CLOSE` | `facaded_handle_close_surface` | CLOSE | `APP_QUIT` |
| `TEARDOWN_ADMIN_CLOSE` | admin `handle_close_surface` | CLOSE | `APP_QUIT` |
| `TEARDOWN_TIMEOUT` | `facaded_poll` timeout scan | CLOSE_ACK | `TIMEOUT` |

**What changed (Phase 1 intent, wire unchanged):**

- Quit / disconnect / close_surface / admin close / timeout are **one
  implementation** (`lifecycle_surface_teardown` / `lifecycle_session_teardown`).
- Timeout is an explicit `TEARDOWN_TIMEOUT` through the funnel (still
  `SURFACE_EV_TIMEOUT` on the SM).
- Admin close no longer `SIGTERM`s the face; it arms `kill_deadline` like every
  other path. App still receives `CMD_FACE_CRASHED` (wire preserved; wrong
  name — fixed when reason codes land in Phase 3).
- close_surface now runs the surface SM (`APP_QUIT`) before free; it used to
  free without `sm_run`.
- “cleanup in 3s” log lie is gone (`FACE_KILL_SECS` is 20, logged as 20).

**Not yet (later phases):** reason codes on the wire, hide-first close, reopen
prompt, REPLACING cutover.

---

## Phase 7–8 (landed): API cleanup + docs

- **`on_last_surface` removed.** Apps use `facade_bind_on_surface_closed`
  (reason, remaining, text). Wire `CMD_LAST_SURFACE` still parsed as a
  deprecated alias into the same callback.
- **Public C headers** — year-versioned SDK tree
  (`facade/sdk/<year>/include/facade/`) aliases the live
  `bind.h` / `face.h` so they cannot drift; installed via
  `bindings/c make install`.
- **Go / Perl / Python:** `OnSurfaceClosed` + `ReopenSurface` (+ close/quit).
- **Apps** (countdown, fonzie, groucho) migrated.
- **Docs synced:** `states.md`, `ipc_flow.md`, `writing_apps.md`,
  `writing_facades.md`, `hot_reload.md`.

---

## Phase 6 (landed): crash reasons + config + on_hide ports

**`lifecycle/crash.c`** — face process death:

- Clears the stale face entry first (respawn-loop comment stays).
- Each `RUNNING` surface: `replace_reason = FACE_RESTARTED` (no
  `switch_face_type` — that field is **swap-only**), then
  `FACE_DISCONNECT → REPLACING` → `begin_replace` respawns the same face type.
- Finish path sends `OK_SURFACE(..., REASON_FACE_RESTARTED)` so bind
  reconnects and replays its var cache.
- App disconnect already maps `TEARDOWN_APP_DISCONNECT → REASON_APP_CRASHED`.

**Config** (`[broker]`):

| Key | Default | Used for |
|---|---|---|
| `close_grace_ms` | 5000 | app response to `SURFACE_CLOSED` |
| `prompt_grace_ms` | 30000 | reopen-prompt user decision |
| `face_kill_ms` | 20000 | idle face `SIGKILL` |

**`on_hide`:**

| Face | Behaviour |
|---|---|
| veneer | `gtk_widget_hide` |
| flintlock | `MinimizeWindow` / `RestoreWindow` on `on_done` |
| waxeye | `wxFrame::Hide` (needs wxWidgets to build here) |
| dandy | JS `{"type":"hide"}` (WebKit bridge) |

---

## Phase 5 (landed): REPLACING cutover (reload / face-swap)

Scenario 2 of V4 lifecycle.

```
RUNNING ──REPLACE(HOT_RELOAD|FACE_SWAP)──► REPLACING
REPLACING ──FACE_READY───────────────────► RUNNING
```

**`lifecycle/replace.c`:**

1. **begin** — `CMD_HIDE_SURFACE(reason)` to the current face (no dialog),
   remember `replace_old_face_idx`, then spawn/attach target face and
   `resolve_and_send_surface` (`CMD_NEW_SURFACE`).
   **Attach-live** (face already READY): nested `sm_run(FACE_READY)` after
   send — the live face never re-sends it; without this SM sticks in
   `REPLACING` and the next reload is rejected (Layer 4 live find).
2. **finish** (on `FACE_READY`) — `CMD_OK_SURFACE(uri, reason)` to the app;
   if the face changed, `CMD_SURFACE_GONE(reason)` to the old face and
   release its `ref_count`.

| Trigger | `replace_reason` | Face |
|---|---|---|
| `CMD_RELOAD_BLUEPRINT` | `HOT_RELOAD` | same (`switch_face_type = NULL`) |
| `CMD_SWITCH_FACE` | `FACE_SWAP` | `switch_face_type = target` |

**Wire:** `CMD_HIDE_SURFACE` (0x3B) facaded→face `u8 reason`.
Destroy uses existing `CMD_SURFACE_GONE` (0x34) + reason.

**Face lib:** `facade_face_on_hide` — hide widgets, do **not** send `CMD_CLOSE`.
**Veneer:** `on_hide` → `gtk_widget_hide`. New tree on `NEW_SURFACE` shows again.

**Not in this cut:** var-cache replay is still bind-side on `OK_SURFACE`
(already worked); REPLACING has no separate timeout (uses face disconnect
/ app quit); other faces (flintlock, waxeye, dandy) need `on_hide` ports.

---

## Phase 4 (landed): hide-first + reopen prompt + Because text

Scenario 1 of V4 lifecycle.

**Wire:**

| Cmd | Dir | Payload |
|---|---|---|
| `CMD_REOPEN_REQUEST` (0x38) | app→facaded | `u16 text_len, text[]` |
| `CMD_PROMPT_REOPEN` (0x39) | facaded→face | `u8 reason, u8 remaining, u16 text_len, text[]` |
| `CMD_REOPEN_RESULT` (0x3A) | face→facaded | `u8` = `REOPEN_OK` \| `REOPEN_FORCE_CLOSE` |

**facaded SM:** `CLOSING + REOPEN_REQUEST → REOPEN_PROMPT` (30s prompt grace);
`REOPEN_PROMPT + REOPEN_OK → RUNNING` (**no rebuild** — same tree);
`+ FORCE_CLOSE → DEAD` (`USER_FORCE_CLOSED`); `+ TIMEOUT/QUIT → DEAD`.

**Hide-first (veneer):** `delete-event` → `gtk_widget_hide` + `CMD_CLOSE(USER_CLOSED)`.
Destroy waits for `CLOSE_ACK` / Force Close / broker `CMD_CLOSE`.

**Reopen prompt (veneer):** Because text + last-window notice if `remaining==0`;
`[OK]` unhide + `REOPEN_OK`; `[Force Close]` destroy + `FORCE_CLOSE`.

**Bind:** `facade_bind_reopen_surface(b, sid, "Unsaved...")`.
**Face:** `facade_face_on_prompt_reopen`, `facade_face_reopen_ok`,
`facade_face_force_close`.

**Still later:** per-surface face SM object (Phase 4 used veneer-local state +
face lib callbacks), Phase 5 REPLACING, Phase 6 crash reasons.

---

## Phase 3 (landed): reason codes + wire

`wire.h` is the single source of truth for `REASON_*` and new opcodes.

| Wire | Payload |
|---|---|
| `CMD_CLOSE` face→facaded | `u8 reason` (default `USER_CLOSED` if absent) |
| `CMD_CLOSE` facaded→face | `u8 reason` (teardown tell) |
| **`CMD_SURFACE_CLOSED` (0x37)** facaded→app | `u8 reason, u8 remaining_count, u16 text_len, text[]` — **replaces `LAST_SURFACE`** |
| `CMD_OK_SURFACE` facaded→app | `[u16 uri_len][uri], u8 reason` (reason optional for old senders) |
| `CMD_LAST_SURFACE` (0x33) | deprecated; bind still parses it |

**Reasons in use:**

| Code | Where set |
|---|---|
| `USER_CLOSED` | face `facade_face_close()` (window X) |
| `APP_QUIT` / `APP_CRASHED` | teardown from quit / disconnect |
| `APP_CLOSE` / `ADMIN_CLOSE` | app / admin `close_surface` |
| `TIMEOUT` | grace expiry |
| `FACE_SWAP` | `OK_SURFACE` after `switch_face_type` (refined in Phase 5/6) |
| `HOT_RELOAD` / `FACE_RESTARTED` | reserved (Phase 5/6) |

**User-close path (end-to-end):**
face `CMD_CLOSE(USER_CLOSED)` → `surf->close_reason` → CLOSING entry sends
`CMD_SURFACE_CLOSED(USER_CLOSED, remaining)` → bind `on_surface_closed`.

Bind: `facade_bind_on_surface_closed` is preferred; `on_last_surface` still
fires (remaining as `running`) for older apps.

**Still missing:** text (“Because…”), reopen prompt (Phase 4), hide-first,
`SURFACE_GONE` destroy reasons to the face viewer.

---

## Phase 2 (landed): SM handlers own effects

Surface SM table and entry actions live in **`surface_sm.c`**. Callers only
decode wire → pick event → `sm_run`. Effects (send, timers, face bookkeeping,
`surface_free`) are inside handlers.

### `sm_run` contract (changed)

- Commits `sm->previous = current`, `sm->current = next` **before** the handler
  (entry-action style). Teardown handlers free the surface slot; writing state
  after the handler would be use-after-free. **Tricky — do not “fix” the order.**
- Handlers that need the door they entered from read `surf->sm.previous`
  (e.g. CLOSING → DEAD sends `CLOSE_ACK`, RUNNING → DEAD sends `CLOSE`).

### Events

| Event | Entry action |
|---|---|
| `REGISTER` | spawn face (`facade_spawn_face`) |
| `FACE_REUSE` | **new** — attach to live face, `ref_count++`, send tree. Replaces `sm_set_state(WAITING_READY)` |
| `FACE_HELLO` | log only (tree send stays in `face_handlers` startup) |
| `FACE_READY` | send `OK_SURFACE` (clears `switch_face_type` if swapping) |
| `FACE_CLOSE` | `lifecycle_effects_begin_close` (grace + `LAST_SURFACE`) |
| `APP_QUIT` / `TIMEOUT` | `lifecycle_effects_die` |
| `FACE_DISCONNECT` (→ DEAD) | `lifecycle_effects_die` |
| `FACE_DISCONNECT` (RUNNING→WAITING_FACE) | **does not free** — respawn keeps the slot |
| `APP_REGISTER` while CLOSING | dies this slot; new surface is a fresh `REGISTER` |

### `sm_set_state` ban

Only remaining use: `surface_free` writes the `DEAD` slot sentinel after
`memset`. That is recycle bookkeeping, not a lifecycle transition. Never use
`sm_set_state` for REGISTER/reuse/error paths.

### Not in handlers yet (Phase 3+)

- `face_handlers` FACE_HELLO still binds the face entry and sends the tree.
- Face-disconnect **respawn** stays in `face_handlers` (Phase 6 `crash.c`).
- Face/lib and bind/lib SMs still have no-op handlers (later phases).
