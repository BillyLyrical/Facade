# libmasque-bind.so — App Library

## Overview

App-facing shared library. Handles all MASQUED/FACE communication.
All protocol complexity lives here — app developers get a clean API.

## Design Principles

- **Complexity inside, simplicity outside.** App devs never see raw messages.
- **Callback-driven.** on_signal, on_var — app reacts to events.
- **Non-blocking.** poll/drain drives the event loop.
- **Multi-surface.** Tracks multiple surfaces with per-surface var cache.
- **Thread-safe.** send_lock + recv_lock. Callbacks can safely send.

## Files

```
bind/
├── bind.h             # Public API (MASQUE_API visibility)
├── bind_internal.h    # Struct internals, bind_surface_t, shared functions
├── bind.c             # Core: connect, session, multi-surface, callbacks, send, event loop
├── bind_recv.c        # Recv dispatch: OK_SURFACE reconnect, CROSSAPP, per-surface routing
├── bind_admin.c       # Admin commands: all CMD_* and CMD_STATE_* wrappers
├── bind_crossapp.c    # Cross-app: declare vars, query targets, send/recv cross-app messages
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

## Thread Safety

Two locks, strict ordering: recv_lock → send_lock (never reversed).

| Lock | Protects |
|------|----------|
| send_lock | All IPC send calls, surface array mutations |
| recv_lock | poll/dispatch, callback registration, state changes |

## State Machine

```
CONNECTING → (HELLO) → WAITING_FACE → (REGISTER) → WAITING_READY
  → (OK_SURFACE, auto-connect to FACE) → RUNNING
  → (FACE_CRASHED or disconnect) → DEAD
```

## Window Close and App Shutdown

### Three-body protocol (Phase 2)

When the user closes a window, the face sends CLOSE to masqued.
Masqued enters SURFACE_CLOSING and sends LAST_SURFACE to the app.
The app must decide: QUIT or REGISTER a new surface.

```
App flow:
  on_close_ack  → window is gone, can exit (or continue if multi-surface)
  on_last_surface → must call masque_bind_quit() or masque_bind_register()
  on_face_crashed → face died unexpectedly, g_running = 0
```

### App quit sequence

1. App calls `masque_bind_quit()` — sends CMD_QUIT (0x01)
2. masqued closes all surfaces, kills face processes
3. masqued sends CLOSE_ACK to any face in CLOSING state
4. masqued cleans up session

### App disconnect (ungraceful)

If the app process dies (SIGKILL, crash, ungraceful exit):
1. masqued detects BIND socket disconnect
2. masqued sends CLOSE to all faces, then kills them
3. No respawn if face was in CLOSING state

### Surface lifecycle

- CLOSE from face → SURFACE_CLOSING → LAST_SURFACE to app → app decides
- App disconnect → all surfaces → DEAD, all faces killed
- App calls quit → all surfaces → DEAD, all faces get CLOSE then killed

### Callbacks for close/shutdown

```c
/* Face closing — app decides quit or new surface */
typedef void (*masque_last_surface_fn)(masque_bind_t *b, uint16_t surface_id,
                                       uint32_t running, void *ud);
int masque_bind_on_last_surface(masque_bind_t *b, masque_last_surface_fn fn, void *ud);

/* Face crashed unexpectedly */
typedef void (*masque_face_crashed_fn)(masque_bind_t *b, void *ud);
int masque_bind_on_face_crashed(masque_bind_t *b, masque_face_crashed_fn fn, void *ud);

/* Masqued disconnected */
typedef void (*masque_disconnected_fn)(masque_bind_t *b, void *ud);
int masque_bind_on_disconnected(masque_bind_t *b, masque_disconnected_fn fn, void *ud);

/* Face ACK'd close request — facade can exit */
void (*on_close_ack)(uint16_t surface_id, void *ud);
```

### Surface switch (hot reload)

To switch a surface to a different blueprint:
1. `masque_bind_register(new_text)` — creates new surface
2. `masque_bind_close_surface(old_id)` — closes old surface

Don't close old first — it may trigger LAST_SURFACE. Register new, then close old.

**Preferred:** Use `masque_bind_reload()` which does both atomically and
suppresses LAST_SURFACE and FACE_CRASHED callbacks during the transition:

```c
masque_bind_reload(b, new_bp_text);
```

Without the reload helper, apps must track a `g_reloading` flag and
suppress `on_last_surface` / `on_face_crashed` during the transition.
This is a common source of crashes — the old surface's LAST_SURFACE
arrives before the new surface is ready, causing premature exit.

## Cross-App Communication (Phase 3)

Masqued-relayed. Apps talk to each other through masqued.

### Declare vars

```c
masque_bind_declare_exposed(b, "status");
masque_bind_declare_accepted(b, "target");
```

### Query targets

```c
masque_bind_query_targets(b);  /* triggers STATE_SESSIONS response */
```

### Send to another app

```c
masque_bind_crossapp_connect(b, target_session);
masque_bind_crossapp_var_get(b, target_session, "status");
masque_bind_crossapp_var_set(b, target_session, "target", TAG_STRING, "value");
masque_bind_crossapp_signal(b, target_session, "play", 0, NULL);
```

### Receive cross-app messages

```c
masque_bind_on_crossapp(b, on_crossapp, NULL);
```

## Public API

```c
/* Connection */
masque_bind_t *masque_bind_connect(const char *masqued_uri);
void           masque_bind_disconnect(masque_bind_t *b);

/* Session setup */
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text);
int masque_bind_quit(masque_bind_t *b);

/* Surface management */
int      masque_bind_close_surface(masque_bind_t *b, uint16_t surface_id);
int      masque_bind_reload(masque_bind_t *b, const char *bp_text);
int      masque_bind_set_surface(masque_bind_t *b, uint16_t surface_id);
uint32_t masque_bind_surface_count(const masque_bind_t *b);
uint16_t masque_bind_surface_at(const masque_bind_t *b, int index);

/* Callbacks */
int masque_bind_on_signal(masque_bind_t *b, const char *name, masque_signal_fn fn, void *ud);
int masque_bind_on_var(masque_bind_t *b, const char *name, masque_var_fn fn, void *ud);
int masque_bind_on_last_surface(masque_bind_t *b, masque_last_surface_fn fn, void *ud);
int masque_bind_on_face_crashed(masque_bind_t *b, masque_face_crashed_fn fn, void *ud);
int masque_bind_on_disconnected(masque_bind_t *b, masque_disconnected_fn fn, void *ud);
int masque_bind_on_ack(masque_bind_t *b, masque_ack_fn fn, void *ud);
int masque_bind_on_state(masque_bind_t *b, masque_state_fn fn, void *ud);
int masque_bind_on_crossapp(masque_bind_t *b, masque_signal_fn fn, void *ud);

/* Send — all require explicit surface_id */
int masque_bind_send_var_to(masque_bind_t *b, uint16_t surface_id, const char *name, uint8_t type, const void *val);
int masque_bind_send_signal_to(masque_bind_t *b, uint16_t surface_id, const char *name, uint8_t type, const void *val);

/* Cross-app */
int masque_bind_declare_exposed(masque_bind_t *b, const char *var_name);
int masque_bind_declare_accepted(masque_bind_t *b, const char *var_name);
int masque_bind_query_targets(masque_bind_t *b);
int masque_bind_crossapp_connect(masque_bind_t *b, uint32_t target_session);
int masque_bind_crossapp_var_get(masque_bind_t *b, uint32_t target, const char *name);
int masque_bind_crossapp_var_set(masque_bind_t *b, uint32_t target, const char *name, uint8_t type, const void *val);
int masque_bind_crossapp_signal(masque_bind_t *b, uint32_t target, const char *name, uint8_t type, const void *val);

/* Event loop */
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
int masque_bind_drain(masque_bind_t *b);
```

## Gotchas

- OK_SURFACE serves both first-connect and reconnect.
- Admin commands use flat CMD_* bytes (0x44–0x56). State queries use flat CMD_STATE_* (0x61–0x6B).
- Cross-app messages go through masqued relay, not direct.
- Var cache is per-surface. On reconnect, only that surface's cache replays.
