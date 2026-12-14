# session — Session & Surface Lifecycle Module

## Purpose

Manages the lifecycle of app sessions and surfaces within facaded.
Handles connection setup, teardown, FACE reuse, blueprint resolution,
face swapping, hot reload, crash recovery, and cross-app communication.

## Files

```
session/
├── session.h          # Public API: session/surface/face functions + cross-app + attach
├── session.c          # Session lifecycle, BIND handlers, surface management
├── surface.c          # Blueprint pipeline (resolve → parse → emit → send)
├── face_handlers.c    # FACE protocol: HELLO, READY, CLOSE, disconnect,
│                      #   FACE_SESSIONS / FACE_ATTACH / FACE_RELEASE (option B)
│                      #   OBSERVE multi-viewer (read-only fan-out)
├── face_swap.c        # Hot reload: face swapping at runtime
├── crossapp.c         # Cross-app: var declarations, target query, relay routing
└── plan.md
```

## Session face stickiness

`facade_session.face_type` is the face this session keeps across close+REGISTER
(`facade_bind_reload` / countdown toggle):

- First REGISTER seeds it from `resolve_app_face` → default.
- `session_switch_face` overwrites it with the swap target.
- Later REGISTERs inherit it — otherwise reload snaps back to the registry face
  (veneer) even after the user swapped to rapture.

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
- CMD_FACE_SESSIONS (0x28), CMD_FACE_ATTACH (0x29), CMD_FACE_RELEASE (0x2A)
- CMD_NEW_SURFACE (0x30), CMD_CLOSE (0x31), CMD_CLOSE_ACK (0x32), CMD_LAST_SURFACE (0x33), CMD_SURFACE_GONE (0x34), CMD_REGISTER (0x35), CMD_INIT (0x36)
- CMD_SEND_BLUEPRINT (0x70), CMD_USE_BLUEPRINT (0x71)
- CMD_CROSSAPP_CONNECT (0x03), CMD_CROSSAPP_VAR_GET (0x04), CMD_CROSSAPP_VAR_SET (0x05), CMD_CROSSAPP_SIGNAL (0x06)
- CMD_DECLARE_EXPOSED (0x55), CMD_DECLARE_ACCEPTED (0x56)

## Responsibilities

### session.c — Lifecycle + BIND handlers

- `session_alloc`, `session_find`, `session_find_by_handle`, `session_free`
- `surface_alloc`, `surface_find_by_id`, `surface_find_by_session`, `surface_free`
- `face_find`, `face_alloc` — `face_find` skips idle+`kill_pending` faces (never resurrect a torn-down face session; one live process per face type)
- `facaded_handle_hello` — session creation, identity, admin check
- `facaded_handle_register` — creates surface, blueprint lookup, spawn or reuse face
- `facaded_handle_quit` — handles app QUIT, sends CLOSE_ACK to CLOSING faces
- `facaded_handle_close_surface` — app-initiated close, forwards to face
- `facaded_handle_disconnect` — ungraceful exit, sends CLOSE_ACK to CLOSING faces
- `facaded_handle_send_blueprint` — stub (Phase 1)
- `facaded_handle_use_blueprint` — stub (Phase 1)

### surface.c — Blueprint pipeline + style hot-reload

- `resolve_and_send_surface(m, surf, f)` — bp_resolve → parse → expand_macros → validate → i18n → emit → send
- Sends CMD_NEW_SURFACE (0x30) to face with tree + stylesheet
- Captures file-backed `style_path`/`style_mtime` for mtime watch
- `surface_send_style_config` — CMD_CONFIG (0x60) with file contents
- `surface_style_watch(m, now)` — facaded_poll timer: mtime moved → CMD_CONFIG
- `surface_style_push_matching(m, face_id, identity)` — after CMD_SET_STYLE;
  exported as `facade_broker_style_push` for admin policy

### face_handlers.c — FACE protocol (three-body close + attach API)

- `facaded_handle_face_hello` — face registration, style dialects, PSK auth;
  completes external TAKE (`external_pending` → seated)
- `facaded_handle_face_ready` — OK_SURFACE or reconnect (if swap pending);
  **seat handles only** (face_handle or pending external) — observers ignored
- `facaded_handle_face_close` — three-body protocol:
  1. Face sends CLOSE → facaded sets SURFACE_CLOSING
  2. facaded sends LAST_SURFACE to app (asks quit or new surface)
  3. App responds QUIT → CLOSE_ACK to face, or REGISTER → NEW_SURFACE to face
  4. 5s timeout → CLOSE_ACK anyway (prevents zombies)
- `facaded_handle_face_disconnect` — clear external attach + observer lists
  for this handle; check SURFACE_CLOSING (don't respawn), auto-respawn otherwise
- `facaded_handle_face_sessions` — list sessions + per-surface seat info (0x28)
- `facaded_handle_face_attach` — TAKE/GIVEN/OBSERVE (0x29):
  - TAKE/GIVEN: arm REPLACE without spawn when external_pending; one seat
  - OBSERVE: multi-viewer read-only — add to `observer_handles[]`, optional
    tree snapshot via `surface_send_tree_to`, **never** REPLACE / external_handle
- `facaded_handle_face_release` — (0x2A): observer → drop from list only;
  external seat → clear attach state, REPLACE with **normal spawn** of `prev_face_type`
- `facaded_attach_timeouts` — pending TAKE hello deadline (facaded_poll)

### Attach surface fields (facaded.h)

| Field | Meaning |
|---|---|
| `prev_face_type` | Release target (saved on first TAKE) |
| `external_handle` | FACE client that owns/will own the seat; -1 = none |
| `external_pending` | TAKE armed, awaiting FACE_HELLO (no spawn) |
| `attach_deadline` | Pending hello timeout; 0 = none |
| `observer_handles[]` | Multi-viewer OBSERVE handles (max 8); fan-out only |
| `observer_count` | Live observer slots in `observer_handles` |

Rules: arm only via `sm_run(REPLACE)`; disconnect ≠ release; crash
respawns current `face_type`; one in-flight replace → busy;
observers never steal the seat (TAKE removes self from observer list).

### face_swap.c — Hot reload

- `session_switch_face(m, new_face_type)` — iterate all sessions/surfaces, spawn new face, mark swap

### crossapp.c — Cross-app communication (facaded relay)

- `facaded_handle_declare_vars` — store exposed/accepted vars per session
- `facaded_handle_query_targets` — return sessions with cross-app vars
- `facaded_handle_crossapp` — relay CMD_CROSSAPP_* messages between sessions
- Security: routing only, no data inspection (relay model)

## Key structures (facaded.h)

```c
typedef enum {
    SURFACE_INIT,
    SURFACE_WAITING_FACE,
    SURFACE_WAITING_READY,
    SURFACE_RUNNING,
    SURFACE_CLOSING,    /* face sent CLOSE, waiting for app decision */
    SURFACE_DEAD
} surface_state_t;

struct facade_surface {
    uint32_t        id;
    surface_state_t state;
    uint32_t        face_idx;
    int             face_handle;
    char           *face_type;
    char           *bp_name, *bp_text, *bp_path;
    char           *switch_face_type;
    time_t          close_deadline;     /* SURFACE_CLOSING: 5s timeout */
};

struct facade_session {
    uint32_t        id;
    int             app_handle;
    char           *app_name, *app_identity;
    pid_t           app_pid;
    int             is_admin;
    facade_surface_t *surfaces;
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
FACE                         FACADED                       APP
  │── CLOSE ─────────────────→│                              │
  │                           │── LAST_SURFACE ─────────────→│
  │                           │                              │ decide:
  │                           │                              │ QUIT or REGISTER
  │                           │←── QUIT ─────────────────────│
  │←── CLOSE_ACK ─────────────│                              │
  │   (face exits)            │                              │
```

## Timeout handling

In `facaded_poll()`, after `poll()` returns:
- Scan all sessions for SURFACE_CLOSING surfaces past deadline
- Send CLOSE_ACK, decrement ref_count, kill face if last user
- Mark surface DEAD

## External dependencies

- `blueprint/` — bp_resolve(), bp_compute_identity(), bp_app_face()
- `i18n/` — i18n translation pipeline
- `parse/` — facade_parse(), facade_validate(), facade_emit()
- `store/` — store_logic_get(), store_pref_get()
- `spawn/` — facade_spawn_face()
