# masqued — Reference Broker Daemon

## Overview

masqued is the reference broker for the Masque system. It manages connections
between apps and facades, parses blueprints, and handles session lifecycle.

**masqued is the sole owner of the database and config.** No other process
reads/writes them directly.

## Architecture

```
                        ┌───────────────────────────────┐
                        │         masqued               │
                        │                               │
  App A ──BIND────────▶│  Session Manager               │
  App B ──BIND────────▶│  Blueprint Parser              │
  Admin ──BIND────────▶│  FACE Spawner                  │
                        │  DB/Config Owner (sole owner) │
                        │  i18n Translation             │
                        │                               │
                        └──────────┬────────────────────┘
                                   │
                    ┌──────────────┼──────────────┐
                    ▼              ▼              ▼
              ┌─────────┐   ┌─────────┐   ┌─────────┐
              │ FACE 1  │   │ FACE 2  │   │ FACE 3  │
              │ (veneer)│   │(rapture)│   │(veneer) │
              └────┬────┘   └────┬────┘   └────┬────┘
                   │             │             │
              App A connects  App B connects  App C connects
              directly to     directly to     directly to
              FACE 1          FACE 2          FACE 3
```

**Key points:**
- masqued has 2 UDS sockets: BIND (for apps) and FACE (for facades)
- After setup, masqued steps aside — apps talk directly to facades
- One FACE process can serve multiple apps (multiple surfaces)
- Admin apps connect via BIND — config whitelist grants CMD_* permission

## Running

systemd (production):
```bash
systemctl --user enable --now masqued
```

masquerade script (development):
```bash
~/.masque/masquerade start|stop|restart|status
```

## Session / Surface Model

```
Session (auth boundary)
├── App connection (one socket)
├── Identity (who, permissions)
├── Surface 1 (window) → face A
├── Surface 2 (window) → face B
└── Surface N
```

- **Session** owns: app connection, identity, admin flag, surface array
- **Surface** owns: face connection, blueprint, lifecycle state
- One session can have many surfaces. They live and die independently.
- App opens a window → surface created. User closes it → surface dies.
- Session never breaks.

## Config

```ini
[broker]
listen = /path/to/bind.sock      # BIND socket path
face_listen = /path/to/face.sock # FACE socket path
db_path = /path/to/store.db      # SQLite database
blueprint_dir = /path/to/bps     # Blueprint file directory
```

Config file: `~/.masque/config` (INI format, defaults if missing).

## IPC Flow

```
1. masqued starts
   bind(~/.masque/sock/bind.sock)  [BIND socket]
   bind(~/.masque/sock/face.sock)  [FACE socket]

2. App starts
   App → masqued : HELLO(App name, flags)
   masqued → App : OK_GET_READY(Session id)
   App → masqued : REGISTER(Blueprint name/text)

3. FACE spawned (or reused)
   masqued spawns FACE process
   FACE → masqued : FACE_HELLO(Session id, FACE Socket URI)

4. Blueprint pipeline
   masqued: parse → validate → i18n translate → emit
   masqued → FACE : NEW_SURFACE(Surface_id, Widget tree)
   FACE → masqued : FACE_READY(Surface_id)

5. Handoff
   masqued → App : OK_SURFACE(Surface id, FACE Socket URI)
   App connects directly to FACE
   App ↔ FACE communicate directly (masqued steps aside)
```

## Message Protocol

See `masque/src/com/wire.h` for all opcodes with comments.

### BIND socket (App ↔ masqued)

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 1 | HELLO | App → broker | Identify app + flags |
| 2 | REGISTER | App → broker | Blueprint + create surface |
| 4 | QUIT | App → broker | Close session + all surfaces |
| 10 | OK_GET_READY | Broker → App | Session ID assigned |
| 11 | OK_SURFACE | Broker → App | Surface created, FACE URI |
| 12 | ERROR | Broker → App | Error message |
| 13 | FACE_CRASHED | Broker → App | Facade process died |
| 40 | RECONNECT | Broker → App | Facade swapped, new URI |
| 50-66 | CMD_* | Admin → broker | DB management + surface control |
| 70-79 | STATE_* | Broker → Admin | DB state responses |

### FACE socket (FACE ↔ masqued)

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 20 | FACE_HELLO | Face → broker | Session ID + listen URI |
| 21 | FACE_READY | Face → broker | Tree rendered, ready |
| 22 | FACE_SIGNAL | Face → broker | User interaction |
| 23 | FACE_VAR | Face → broker | Widget state update |
| 31 | NEW_SURFACE | Broker → face | Widget tree to render |
| 32 | CLOSE_SURFACE | Bidirectional | Destroy surface |
| 33 | VAR_SET | Broker → face | Update var binding |
| 34 | SIGNAL_SEND | Broker → face | Inject signal |

## Session Lifecycle

```
SURFACE_INIT → SURFACE_WAITING_FACE → SURFACE_WAITING_READY → SURFACE_RUNNING → SURFACE_DEAD
```

## FACE Management

- One FACE process per face type (e.g. "veneer")
- Shared across multiple app sessions via ref_count
- FACE crash → automatic respawn + MSG_RECONNECT
- masqued_free() sends SIGTERM to all faces on shutdown

## Blueprint Pipeline

```
App sends blueprint text/name
  → masqued resolves (text direct, or DB lookup)
  → masque_parse() — flat-array AST
  → masque_expand_macros() — parameter substitution
  → masque_validate() — schema check
  → i18n_translate_tree() — @key replacement
  → masque_emit() — binary widget tree
  → NEW_SURFACE to FACE
```

## Shared Libraries

### libmasque-bind.so (app-facing)

```c
masque_bind_t *masque_bind_connect(const char *masqued_uri);
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp);
int masque_bind_send_var_to(masque_bind_t *b, uint16_t surface_id, ...);
int masque_bind_close_surface(masque_bind_t *b, uint16_t surface_id);
int masque_bind_poll(masque_bind_t *b, int timeout_ms);
```

Thread-safe: send_lock + recv_lock. Multi-surface: tracks multiple
face connections with per-surface var cache.

### libmasque-face.so (facade-facing)

```c
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_on_close(masque_face_conn_t *f, face_close_fn fn, void *ud);
int masque_face_drain(masque_face_conn_t *f);
```

All callbacks receive `surface_id`. Close callback for hot reload.

## Admin Commands

| Opcode | Command | Purpose |
|--------|---------|---------|
| 50 | CMD_ADD_BLUEPRINT | Register blueprint |
| 51 | CMD_REMOVE_BLUEPRINT | Remove blueprint |
| 52 | CMD_SAVE_BLUEPRINT | Save blueprint to disk |
| 53 | CMD_ADD_FACADE | Register facade binary |
| 54 | CMD_REMOVE_FACADE | Remove facade |
| 55 | CMD_SET_DEFAULT_FACADE | Set default facade |
| 56 | CMD_SET_PREF | Set preference |
| 57 | CMD_REGISTER_LOGIC | Bind app → blueprint → facade |
| 58 | CMD_REMOVE_LOGIC | Remove binding |
| 59 | CMD_ADD_TRANSLATION | Add i18n entry |
| 60 | CMD_SET_LANGUAGE | Set facade language |
| 61 | CMD_CLEAR_CACHE | Clear caches |
| 62 | CMD_IMPORT_I18N | Import .i18n files |
| 63 | CMD_SET_FONT | Set font preference |
| 64 | CMD_SWITCH_FACADE | Swap all sessions to new facade |
| 65 | CMD_RELOAD_BLUEPRINT | Re-parse and re-send trees |
| 66 | CMD_CLOSE_SURFACE | Forcibly close any surface |

## Files

```
masqued/
├── masqued.h              # Types: masque_surface_t, masque_session_t, masque_face_t
├── masqued.c              # Main loop, event dispatch, shutdown cleanup
├── main.c                 # Entry point, config, signal handling
├── internal.h             # Shared utilities
├── session/
│   ├── session.h          # Public API
│   ├── session.c          # Session lifecycle, BIND handlers, surface management
│   ├── surface.c          # Blueprint pipeline (resolve → parse → emit → send)
│   ├── face_handlers.c    # FACE_HELLO, FACE_READY, disconnect, crash recovery
│   └── face_swap.c        # Hot reload: facade swapping at runtime
├── admin/
│   ├── admin.h            # Entry point
│   ├── admin_cmd.c        # CMD_* handlers
│   └── admin_state.c      # STATE_* handlers
├── spawn.h/c              # FACE process spawning via posix_spawn
├── blueprint/             # Blueprint resolution (bp_resolve, bp_compute_identity)
├── i18n/                  # Translation engine + file import
├── parse/                 # Blueprint parser + macro expansion
├── store/                 # SQLite store
```
