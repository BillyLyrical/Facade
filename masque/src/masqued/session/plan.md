# session — Session Lifecycle Module

## Purpose

Manages the lifecycle of app and FACE sessions within masqued. Handles
connection setup, teardown, FACE reuse, blueprint resolution, and facade
swapping.

## Files

```
session/
├── session.h          # Public API for all session/face functions
├── session.c          # Session/face lifecycle + BIND protocol handlers
├── surface.c          # Blueprint pipeline (resolve → parse → validate → emit)
├── face_handlers.c    # FACE protocol handlers (FACE_HELLO, FACE_READY, disconnect)
├── face_swap.c        # Hot reload: facade swapping at runtime
└── plan.md            # This file
```

## Dependency graph

```
session.c  ──→  surface.c  (resolve_and_send_surface)
face_handlers.c  ──→  surface.c
face_swap.c  ──→  surface.c, session.h (session_find, face_find, etc.)
```

All four include `session.h` for shared types and declarations.

## Responsibilities

### session.c — Lifecycle + BIND handlers
- `session_alloc`, `session_find`, `session_find_by_handle`, `session_free`
- `face_find`, `face_alloc`
- `masqued_handle_hello` — session creation, identity, admin check
- `masqued_handle_register` — blueprint name, facade lookup, spawn or reuse
- `masqued_handle_quit` — CLOSE_SURFACE, ref count, kill face if last user
- `masqued_handle_disconnect` — same as QUIT for ungraceful exits

### surface.c — Blueprint pipeline
- `resolve_and_send_surface` — bp_resolve → parse → validate → i18n → emit → NEW_SURFACE

### face_handlers.c — FACE protocol
- `masqued_handle_face_hello` — face registration, style dialects, PSK auth
- `masqued_handle_face_ready` — OK_SURFACE or MSG_RECONNECT (if swap pending)
- `masqued_handle_face_disconnect` — notify sessions, clean up face entry

### face_swap.c — Hot reload
- `session_switch_facade` — iterate sessions, spawn new face, mark swap

## Key structures

Defined in `masqued.h`:

- `masque_session_t` — per-app session state (identity, bp name, face_idx, surface_id, switch_face_type)
- `masque_face_t` — per-FACE process state (type, pid, uri, ref_count)
- `session_state_t` — INIT → WAITING_FACE → WAITING_READY → RUNNING → DEAD

## External dependencies

- `blueprint/` — bp_resolve(), bp_compute_identity(), bp_app_facade()
- `i18n/` — i18n translation pipeline
- `parse/` — masque_parse(), masque_validate(), masque_emit()
- `store/` — store_logic_get(), store_pref_get()
- `spawn/` — masque_spawn_face()
