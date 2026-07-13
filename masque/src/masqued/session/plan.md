# session — Session & Surface Lifecycle Module

## Purpose

Manages the lifecycle of app sessions and surfaces within masqued.
Handles connection setup, teardown, FACE reuse, blueprint resolution,
facade swapping, hot reload, and crash recovery.

## Files

```
session/
├── session.h          # Public API: session/surface/face functions
├── session.c          # Session lifecycle, BIND handlers, surface management
├── surface.c          # Blueprint pipeline (resolve → parse → emit → send)
├── face_handlers.c    # FACE protocol: HELLO, READY, disconnect, crash recovery
├── face_swap.c        # Hot reload: facade swapping at runtime
└── plan.md
```

## Dependency graph

```
session.c      ──→  surface.c  (resolve_and_send_surface)
face_handlers.c ──→  surface.c
face_swap.c     ──→  surface.c, session.h
```

All include `session.h` for shared types.

## Responsibilities

### session.c — Lifecycle + BIND handlers

- `session_alloc`, `session_find`, `session_find_by_handle`, `session_free`
- `surface_alloc`, `surface_find_by_id`, `surface_find_by_session`, `surface_free`
- `face_find`, `face_alloc`
- `masqued_handle_hello` — session creation, identity, admin check
- `masqued_handle_register` — creates surface, blueprint lookup, spawn or reuse face
- `masqued_handle_quit` — CLOSE_SURFACE all, ref count, kill face if last user
- `masqued_handle_close_surface` — close one surface, session survives
- `masqued_handle_disconnect` — same as QUIT for ungraceful exits

### surface.c — Blueprint pipeline

- `resolve_and_send_surface(m, surf, f)` — bp_resolve → parse → expand_macros → validate → i18n → emit → send
- Closes old surface (MSG_CLOSE_SURFACE) before sending new one (for hot reload)

### face_handlers.c — FACE protocol

- `masqued_handle_face_hello` — face registration, style dialects, PSK auth
- `masqued_handle_face_ready` — OK_SURFACE or MSG_RECONNECT (if swap pending)
- `masqued_handle_face_disconnect` — notify sessions, auto-respawn, crash recovery

### face_swap.c — Hot reload

- `session_switch_facade(m, new_face_type)` — iterate all sessions/surfaces, spawn new face, mark swap

## Key structures (masqued.h)

```c
struct masque_surface {
    uint32_t        id;             /* wire protocol key */
    surface_state_t state;
    uint32_t        face_idx;       /* index into m->faces */
    int             face_handle;
    char           *face_type;
    char           *bp_name, *bp_text, *bp_path;
    char           *switch_face_type;
};

struct masque_session {
    uint32_t        id;
    int             app_handle;
    char           *app_name, *app_identity;
    pid_t           app_pid;
    int             is_admin;
    masque_surface_t *surfaces;     /* dynamic array */
    uint32_t        surface_count, surface_cap;
};
```

## External dependencies

- `blueprint/` — bp_resolve(), bp_compute_identity(), bp_app_facade()
- `i18n/` — i18n translation pipeline
- `parse/` — masque_parse(), masque_validate(), masque_emit()
- `store/` — store_logic_get(), store_pref_get()
- `spawn/` — masque_spawn_face()
