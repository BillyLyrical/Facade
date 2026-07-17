# session — Session & Surface Lifecycle Module

## Purpose

Manages the lifecycle of app sessions and surfaces within masqued.
Handles connection setup, teardown, FACE reuse, blueprint resolution,
facade swapping, hot reload, crash recovery, and cross-app communication.

## Files

```
session/
├── session.h          # Public API: session/surface/face functions + cross-app
├── session.c          # Session lifecycle, BIND handlers, surface management
├── surface.c          # Blueprint pipeline (resolve → parse → emit → send)
├── face_handlers.c    # FACE protocol: HELLO, READY, CLOSE (three-body), disconnect
├── face_swap.c        # Hot reload: facade swapping at runtime
├── crossapp.c         # Cross-app: var declarations, target query, relay routing
└── plan.md
```

## Dependency graph

```
session.c       ──→  surface.c, crossapp.c  (resolve_and_send_surface)
face_handlers.c ──→  surface.c
face_swap.c     ──→  surface.c, session.h
crossapp.c      ──→  session.h
```

All include `session.h` for shared types.

## Wire Format

4-byte small header:
```
[cmd:u8][session:u16][surface:u8]
```

Flat command dispatch (no family+sub hierarchy). Each command is one unique byte.
Expanded 16-byte header stubbed for future (negative cmd byte).

Commands handled by this module:
- CMD_HELLO (0x00), CMD_QUIT (0x01), CMD_SHUTDOWN (0x02)
- CMD_OK_HELLO (0x12), CMD_OK_SURFACE (0x13)
- CMD_FACE_HELLO (0x20), CMD_FACE_READY (0x21), CMD_FACE_CRASHED (0x25)
- CMD_NEW_SURFACE (0x30), CMD_CLOSE (0x31), CMD_CLOSE_ACK (0x32), CMD_LAST_SURFACE (0x33), CMD_SURFACE_GONE (0x34), CMD_REGISTER (0x35), CMD_INIT (0x36)
- CMD_SEND_BLUEPRINT (0x70), CMD_USE_BLUEPRINT (0x71)
- CMD_CROSSAPP_CONNECT (0x03), CMD_CROSSAPP_VAR_GET (0x04), CMD_CROSSAPP_VAR_SET (0x05), CMD_CROSSAPP_SIGNAL (0x06)
- CMD_DECLARE_EXPOSED (0x55), CMD_DECLARE_ACCEPTED (0x56)

## Responsibilities

### session.c — Lifecycle + BIND handlers

- `session_alloc`, `session_find`, `session_find_by_handle`, `session_free`
- `surface_alloc`, `surface_find_by_id`, `surface_find_by_session`, `surface_free`
- `face_find`, `face_alloc`
- `masqued_handle_hello` — session creation, identity, admin check
- `masqued_handle_register` — creates surface, blueprint lookup, spawn or reuse face
- `masqued_handle_quit` — handles app QUIT, sends CLOSE_ACK to CLOSING faces
- `masqued_handle_close_surface` — app-initiated close, forwards to face
- `masqued_handle_disconnect` — ungraceful exit, sends CLOSE_ACK to CLOSING faces
- `masqued_handle_send_blueprint` — stub (Phase 1)
- `masqued_handle_use_blueprint` — stub (Phase 1)

### surface.c — Blueprint pipeline

- `resolve_and_send_surface(m, surf, f)` — bp_resolve → parse → expand_macros → validate → i18n → emit → send
- Sends CMD_NEW_SURFACE (0x30) to face with tree + stylesheet

### face_handlers.c — FACE protocol (three-body close)

- `masqued_handle_face_hello` — face registration, style dialects, PSK auth
- `masqued_handle_face_ready` — OK_SURFACE or reconnect (if swap pending)
- `masqued_handle_face_close` — three-body protocol:
  1. Face sends CLOSE → masqued sets SURFACE_CLOSING
  2. masqued sends LAST_SURFACE to app (asks quit or new surface)
  3. App responds QUIT → CLOSE_ACK to face, or REGISTER → NEW_SURFACE to face
  4. 5s timeout → CLOSE_ACK anyway (prevents zombies)
- `masqued_handle_face_disconnect` — check SURFACE_CLOSING (don't respawn), auto-respawn otherwise

### face_swap.c — Hot reload

- `session_switch_facade(m, new_face_type)` — iterate all sessions/surfaces, spawn new face, mark swap

### crossapp.c — Cross-app communication (masqued relay)

- `masqued_handle_declare_vars` — store exposed/accepted vars per session
- `masqued_handle_query_targets` — return sessions with cross-app vars
- `masqued_handle_crossapp` — relay CMD_CROSSAPP_* messages between sessions
- Security: routing only, no data inspection (relay model)

## Key structures (masqued.h)

```c
typedef enum {
    SURFACE_INIT,
    SURFACE_WAITING_FACE,
    SURFACE_WAITING_READY,
    SURFACE_RUNNING,
    SURFACE_CLOSING,    /* face sent CLOSE, waiting for app decision */
    SURFACE_DEAD
} surface_state_t;

struct masque_surface {
    uint32_t        id;
    surface_state_t state;
    uint32_t        face_idx;
    int             face_handle;
    char           *face_type;
    char           *bp_name, *bp_text, *bp_path;
    char           *switch_face_type;
    time_t          close_deadline;     /* SURFACE_CLOSING: 5s timeout */
};

struct masque_session {
    uint32_t        id;
    int             app_handle;
    char           *app_name, *app_identity;
    pid_t           app_pid;
    int             is_admin;
    masque_surface_t *surfaces;
    uint32_t        surface_count, surface_cap;
    /* Cross-app */
    crossapp_var_t  exposed[32];
    uint32_t        exposed_count;
    crossapp_var_t  accepted[32];
    uint32_t        accepted_count;
};
```

## Surface states

```
INIT → WAITING_FACE → WAITING_READY → RUNNING
  → (face sends CLOSE) → CLOSING → (app QUIT → CLOSE_ACK) → DEAD
  → (face sends CLOSE) → CLOSING → (app REGISTER → NEW_SURFACE) → WAITING_READY
  → (timeout 5s) → CLOSE_ACK → DEAD
  → (app disconnect) → CLOSE_ACK → DEAD
```

## Three-body close protocol

```
FACE                         MASQUED                       APP
  │── CLOSE ─────────────────→│                              │
  │                           │── LAST_SURFACE ─────────────→│
  │                           │                              │ decide:
  │                           │                              │ QUIT or REGISTER
  │                           │←── QUIT ─────────────────────│
  │←── CLOSE_ACK ─────────────│                              │
  │   (face exits)            │                              │
```

## Timeout handling

In `masqued_poll()`, after `poll()` returns:
- Scan all sessions for SURFACE_CLOSING surfaces past deadline
- Send CLOSE_ACK, decrement ref_count, kill face if last user
- Mark surface DEAD

## External dependencies

- `blueprint/` — bp_resolve(), bp_compute_identity(), bp_app_facade()
- `i18n/` — i18n translation pipeline
- `parse/` — masque_parse(), masque_validate(), masque_emit()
- `store/` — store_logic_get(), store_pref_get()
- `spawn/` — masque_spawn_face()
