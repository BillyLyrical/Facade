# libfacade-bind.so — App Library

## Overview

App-facing shared library. Handles all FACADED/FACE communication.
All protocol complexity lives here — app developers get a clean API.

## Design Principles

- **Complexity inside, simplicity outside.** App devs never see raw messages.
- **Callback-driven.** on_signal, on_var — app reacts to events.
- **Non-blocking.** poll/drain drives the event loop.
- **Multi-surface.** Tracks multiple surfaces with per-surface var cache.
- **Send-safe.** send_lock + recv_lock; callbacks on owner poll thread; no nested drain. See `facade/doc/concurrency.md`.

## Files

```
bind/
├── bind.h             # Public API (FACADE_API visibility)
├── bind_internal.h    # Struct internals, bind_surface_t, shared functions
├── bind.c             # Core: connect, session, multi-surface, callbacks, send, event loop
├── bind_recv.c        # Recv dispatch: OK_SURFACE reconnect, per-surface routing
├── bind_admin.c       # Admin commands: all CMD_* and CMD_STATE_* wrappers
└── plan.md
```

## Wire Format

4-byte small header:
```
[cmd:u8][session:u16][surface:u8]
```

Flat command dispatch. Each command is one unique byte. No family+sub hierarchy.
`bind_build_msg(cmd, session, surface, extra, extra_len, out_len)` builds messages.
Expanded 16-byte header stubbed for future (negative cmd byte).

## Multi-Surface Tracking

Each surface has its own face_conn and var cache.
surface_id is uint8_t on wire and internally.

**List truth (live surfaces only):**

| Event | Effect |
|-------|--------|
| OK_SURFACE / auto_connect | add, clear `reloading`, fire `on_surface_ready` |
| SURFACE_CLOSED (broker) | remove if present; fire `on_surface_closed` only if was known **and** not reloading |
| `facade_bind_close_surface` | remove after send |
| `facade_bind_reload` | set `reloading`; snapshot sids; close each; register; clear `reloading` on register fail or disconnect |

Apps keep policy (exit on last close, push vars on ready). Do not mirror the surface list or keep a dead-sid list.

## Gated-mirror observer vars (mux.md A1–A6)

Observers watch via the broker FACE socket, not a second `face_conn`. Bind is
the sole `var_cache` (A3) and mirrors only when the broker says someone is
watching (A1 — gate, not always-on):

| Event | Effect |
|-------|--------|
| `CMD_BIND_OBSERVERS` (`count`, `replay`, `dest`) | `observer_mirror = (count > 0)`; `replay=1` → `bind_var_cache_snapshot` to `dest` |
| `bind_var_cache_snapshot` | `CMD_BIND_SNAPSHOT [dest][n]` then n×`CMD_FACE_VAR`, under `send_lock` so live sends cannot interleave (broker `snap_left` is exact) |
| `facade_bind_send_var_to` / `_signal_to` | also copy to the bind socket when `observer_mirror` |
| face-originated `FACE_VAR` / `FACE_SIGNAL` | `bind_mirror_raw` copy when `observer_mirror` |

Seat display path is unchanged: `face_conn` still gets every var directly.

## Thread Safety

Normative: [`../../doc/concurrency.md`](../../doc/concurrency.md) (C1–C3).

Two locks, strict ordering: recv_lock → send_lock (never reversed).

| Lock | Protects |
|------|----------|
| send_lock | All IPC send calls, surface array mutations |
| recv_lock | poll/dispatch, callback registration, state changes |

Send APIs: any thread. Poll/drain: owner thread only. Nested poll/drain from a callback → `FACADE_BIND_ERR_REENTRANT`.

## State Machine

```
CONNECTING → (HELLO) → WAITING_FACE → (REGISTER) → WAITING_READY
  → (OK_SURFACE, auto-connect to FACE) → RUNNING
  → (FACE_CRASHED or disconnect) → DEAD
```

## Window Close and App Shutdown

### Three-body protocol (Phase 2)

When the user closes a window, the face sends CLOSE to facaded.
Facaded enters SURFACE_CLOSING and sends LAST_SURFACE to the app.
The app must decide: QUIT or REGISTER a new surface.

```
App flow:
  on_close_ack  → window is gone, can exit (or continue if multi-surface)
  on_last_surface → must call facade_bind_quit() or facade_bind_register()
  on_face_crashed → face died unexpectedly, g_running = 0
```

### App quit sequence

1. App calls `facade_bind_quit()` — sends CMD_QUIT (0x01)
2. facaded closes all surfaces, kills face processes
3. facaded sends CLOSE_ACK to any face in CLOSING state
4. facaded cleans up session

### App disconnect (ungraceful)

If the app process dies (SIGKILL, crash, ungraceful exit):
1. facaded detects BIND socket disconnect
2. facaded sends CLOSE to all faces, then kills them
3. No respawn if face was in CLOSING state

### Surface lifecycle

- CLOSE from face → SURFACE_CLOSING → LAST_SURFACE to app → app decides
- App disconnect → all surfaces → DEAD, all faces killed
- App calls quit → all surfaces → DEAD, all faces get CLOSE then killed

### Callbacks for close/shutdown

```c
/* Face closing — app decides quit or new surface */
typedef void (*facade_last_surface_fn)(facade_bind_t *b, uint16_t surface_id,
                                       uint32_t running, void *ud);
int facade_bind_on_last_surface(facade_bind_t *b, facade_last_surface_fn fn, void *ud);

/* Face crashed unexpectedly */
typedef void (*facade_face_crashed_fn)(facade_bind_t *b, void *ud);
int facade_bind_on_face_crashed(facade_bind_t *b, facade_face_crashed_fn fn, void *ud);

/* Facaded disconnected */
typedef void (*facade_disconnected_fn)(facade_bind_t *b, void *ud);
int facade_bind_on_disconnected(facade_bind_t *b, facade_disconnected_fn fn, void *ud);

/* Face ACK'd close request — face can exit */
void (*on_close_ack)(uint16_t surface_id, void *ud);
```

### Surface switch (hot reload)

To switch a surface to a different blueprint:
1. `facade_bind_register(new_text)` — creates new surface
2. `facade_bind_close_surface(old_id)` — closes old surface

Don't close old first — it may trigger LAST_SURFACE. Register new, then close old.

**Preferred:** Use `facade_bind_reload()` which does both atomically and
suppresses LAST_SURFACE, FACE_CRASHED, and SURFACE_CLOSED callbacks during the transition:

```c
facade_bind_on_surface_ready(b, on_ready, ud);  /* re-push vars here */
facade_bind_reload(b, new_bp_text);
```

Bind clears `reloading` when the first new surface is added and fires
`on_surface_ready(sid, reason)`. Apps must not keep their own reload flag
for close/crash suppression — only optional UI “switch in progress” until ready.

## Public API

```c
/* Connection */
facade_bind_t *facade_bind_connect(const char *facaded_uri);
void           facade_bind_disconnect(facade_bind_t *b);

/* Session setup */
int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp_name_or_text);
int facade_bind_quit(facade_bind_t *b);

/* Surface management */
int      facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id);
int      facade_bind_reload(facade_bind_t *b, const char *bp_text);
int      facade_bind_set_surface(facade_bind_t *b, uint16_t surface_id);
uint32_t facade_bind_surface_count(const facade_bind_t *b);
uint16_t facade_bind_surface_at(const facade_bind_t *b, int index);

/* Callbacks */
int facade_bind_on_signal(facade_bind_t *b, const char *name, facade_signal_fn fn, void *ud);
int facade_bind_on_var(facade_bind_t *b, const char *name, facade_var_fn fn, void *ud);
int facade_bind_on_last_surface(facade_bind_t *b, facade_last_surface_fn fn, void *ud);
int facade_bind_on_surface_closed(facade_bind_t *b, facade_surface_closed_fn fn, void *ud);
int facade_bind_on_surface_ready(facade_bind_t *b, facade_surface_ready_fn fn, void *ud);
int facade_bind_on_face_crashed(facade_bind_t *b, facade_face_crashed_fn fn, void *ud);
int facade_bind_on_disconnected(facade_bind_t *b, facade_disconnected_fn fn, void *ud);
int facade_bind_on_ack(facade_bind_t *b, facade_ack_fn fn, void *ud);
int facade_bind_on_state(facade_bind_t *b, facade_state_fn fn, void *ud);

/* Send — all require explicit surface_id */
int facade_bind_send_var_to(facade_bind_t *b, uint16_t surface_id, const char *name, uint8_t type, const void *val);
int facade_bind_send_signal_to(facade_bind_t *b, uint16_t surface_id, const char *name, uint8_t type, const void *val);

/* Event loop */
int facade_bind_poll(facade_bind_t *b, int timeout_ms);
int facade_bind_drain(facade_bind_t *b);
```

## Gotchas

- OK_SURFACE serves both first-connect and reconnect.
- Admin commands use flat CMD_* bytes (0x44–0x58). State queries use flat CMD_STATE_* (0x61–0x6B).
- Var cache is per-surface. On reconnect, only that surface's cache replays.
