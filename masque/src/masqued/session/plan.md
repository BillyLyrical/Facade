# session — Session Lifecycle Module

## Purpose

Manages the lifecycle of app and FACE sessions within masqued. Handles
connection setup, teardown, FACE reuse, and the blueprint→NEW_SURFACE
pipeline.

## Responsibilities

- **Session creation/destruction** — alloc, find, free
- **FACE management** — find, alloc, ref counting, crash handling
- **Protocol handlers** — HELLO, REGISTER, QUIT, disconnect, FACE_HELLO, FACE_READY
- **Blueprint pipeline** — calls `bp_resolve()`, parse→validate→i18n→emit, sends NEW_SURFACE

## Files

```
session/
├── session.h     # Internal API (session_alloc, face_find, etc.)
├── session.c     # All session/FACE handling
└── plan.md       # This file
```

## Why a subdirectory?

Session handling is the most complex part of masqued and will grow with:
- Per-app identity directory integration (app_hash.md phases)
- Checksum verification on blueprint resolution
- Session slot reuse (currently unbounded array growth)
- Possible multi-FACE support

Splitting into a subdirectory now makes future decomposition natural —
FACE handlers, disconnect handlers, and the blueprint pipeline can each
become their own file under `session/` without changing the build structure.

## Key structures

Defined in `masqued.h`:

- `masqued_session_t` — per-app session state (identity, bp name, face_idx, surface_id)
- `masque_face_t` — per-FACE process state (type, pid, uri, ref_count)
- `session_state_t` — INIT → WAITING_FACE → WAITING_READY → RUNNING → DEAD

## External dependencies

- `blueprint/` — bp_resolve(), bp_compute_identity(), bp_app_facade()
- `i18n/` — i18n translation pipeline
- `parse/` — masque_parse(), masque_validate(), masque_emit()
- `store/` — store_logic_get(), store_pref_get()
- `admin/` — admin_handle() for CMD_* dispatch
