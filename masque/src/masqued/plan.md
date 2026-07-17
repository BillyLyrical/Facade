# masqued — Broker Daemon

## Overview

masqued is the reference broker. Two UDS sockets (BIND + FACE), manages
sessions and surfaces, spawns FACE processes, parses blueprints, routes
messages. Admin apps (groucho) connect via BIND to manage the DB.

## Architecture

```
  App A ──BIND────────▶ masqued ──FACE──▶ veneer (renders App A)
  App B ──BIND────────▶         ──FACE──▶ veneer (renders App B)
  Admin ──BIND────────▶         ──FACE──▶ veneer (renders Admin)
```

After setup, masqued steps aside — apps talk directly to facades.
One FACE can serve multiple apps (multiple surfaces).

## Session / Surface Model

```
Session (auth boundary)
├── App connection (one socket)
├── Identity, admin flag
├── Surface 1 → face A (window)
├── Surface 2 → face B (window)
└── Surface N
```

Sessions live as long as the app is connected. Surfaces come and go.
App opens a window → surface created. User closes it → surface dies.

## Files

```
masqued/
├── masqued.h          # Types: surface, session, face, API
├── masqued.c          # Main loop, event dispatch, shutdown cleanup
├── main.c             # Entry point, config, signal handling
├── internal.h         # Shared utilities
├── session/           # Session & surface lifecycle
├── admin/             # CMD_* handlers, STATE_* queries
├── spawn.h/c          # FACE process spawning
├── blueprint/         # Blueprint resolution
├── i18n/              # Translation engine
├── parse/             # Blueprint parser + macro expansion
├── store/             # SQLite store
```

## IPC Flow

```
1. App → HELLO → masqued creates session
2. App → REGISTER(bp) → masqued creates surface
3. masqued spawns/reuses FACE
4. FACE → FACE_HELLO → masqued resolves blueprint → sends NEW_SURFACE
5. FACE → FACE_READY → masqued sends OK_SURFACE to app
6. App connects directly to FACE → handshake → done
7. App ↔ FACE communicate directly (masqued steps aside)
```

## Session Lifecycle

```
SURFACE_INIT → SURFACE_WAITING_FACE → SURFACE_WAITING_READY
  → SURFACE_RUNNING → SURFACE_DEAD
```

## Shutdown

`masqued_free()` sends SIGTERM to all face processes before cleanup.
Previously faces were orphaned.

## Key Design Decisions

1. **Session/surface split** — one session, many surfaces. Surfaces live and die independently.
2. **FACE sharing** — one FACE process per type, ref_count tracks usage.
3. **Blueprint pipeline** — resolve → parse → expand_macros → validate → i18n → emit → send.
4. **Admin gate** — config allowlist, not DB. Prevents privilege escalation.
5. **Crash recovery** — FACE crash → auto-respawn → var cache replay.
6. **Hot reload** — CMD_RELOAD_BLUEPRINT re-parses and re-sends trees.
7. **Shutdown cleanup** — SIGTERM all faces on exit.
8. **Flat command dispatch** — jump tables indexed by cmd byte (CMD_COUNT=114). O(1), no nested switch.
