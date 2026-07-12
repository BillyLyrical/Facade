# masqued — Reference Broker Daemon

## Overview

masqued is the reference broker for the Masque system. It manages connections between apps and facades, parses blueprints, and handles session lifecycle.

**masqued is the sole owner of the database and config.** No other process reads/writes them directly.

## Architecture

```
                        ┌──────────────────────────────┐
                        │         masqued               │
                        │                               │
  App A ──BIND────────▶│  Session Manager              │
  App B ──BIND────────▶│  Blueprint Parser             │
  Admin ──BIND────────▶│  FACE Spawner                 │
                        │  DB/Config Owner (sole owner) │
                        │  i18n Translation             │
                        │                               │
                        └──────────┬───────────────────┘
                                   │
                    ┌──────────────┼──────────────┐
                    ▼              ▼              ▼
              ┌─────────┐   ┌─────────┐   ┌─────────┐
              │ FACE 1  │   │ FACE 2  │   │ FACE 3  │
              │ (veneer)│   │(kaleido)│   │(veneer) │
              └────┬────┘   └────┬────┘   └────┬─────┘
                   │             │             │
              App A connects  App B connects  App C connects
              directly to     directly to     directly to
              FACE 1          FACE 2          FACE 3
```

**Key points:**
- masqued has 2 UDS sockets: BIND (for apps) and FACE (for facades)
- After setup, masqued steps aside — apps talk directly to facades
- One FACE process can serve multiple apps (multiple surfaces)
- Admin apps connect via BIND like any app — config whitelist grants CMD_* permission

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
   App → masqued : REGISTER(Blueprint name/text, facade preference)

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

## Session Lifecycle

Session IDs are monotonically increasing (`next_session_id++`). They are
never reused within a masqued lifetime. `session_count` also only increases —
when a session dies, its slot is zeroed but not reclaimed. The sessions array
grows unbounded over time. This is intentional: the slots are cheap, and
dead sessions are skipped by `session_find()`. In practice, a desktop session
will never hit the limit. If it matters someday, a free-list or slot reuse
can be added without changing the ID scheme.

## Shared Libraries

### libmasque-bind.so (app-facing)

Apps link against this. Handles MASQUED/FACE communication.

```c
masque_bind_t *masque_bind_connect(const char *masqued_uri);
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin);
int masque_bind_register(masque_bind_t *b, const char *bp, const char *facade);
int masque_bind_recv(masque_bind_t *b, ...);
```

### libmasque-face.so (facade-facing)

Facades link against this. Handles MASQUED/BIND communication.

```c
masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id);
int masque_face_hello(masque_face_conn_t *f, const char *listen_uri);
int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id);
int masque_face_recv(masque_face_conn_t *f, ...);
```

Both libraries link against `libipc.a` (src/com/) for non-blocking UDS communication.

## Message Protocol

### BIND socket (App ↔ masqued)

| Type | Name | Direction | Purpose |
|------|------|-----------|---------|
| 1 | HELLO | App → masqued | Identify app + flags |
| 2 | REGISTER | App → masqued | Blueprint + facade preference |
| 3 | BLUEPRINT_TEXT | App → masqued | Full blueprint text |
| 4 | QUIT | App → masqued | Disconnect |
| 10 | OK_GET_READY | masqued → App | Session ID assigned |
| 11 | OK_SURFACE | masqued → App | FACE URI for direct connection |
| 12 | ERROR | masqued → App | Error message |
| 13 | FACE_CRASHED | masqued → App | FACE process died |
| 50-60 | CMD_* | Admin → masqued | DB management commands |
| 70-75 | STATE_* | masqued → Admin | DB state responses |

### FACE socket (FACE ↔ masqued)

| Type | Name | Direction | Purpose |
|------|------|-----------|---------|
| 20 | FACE_HELLO | FACE → masqued | Session ID + listen URI |
| 21 | FACE_READY | FACE → masqued | Surface built, ready |
| 22 | FACE_SIGNAL | FACE → masqued | Signal from face |
| 23 | FACE_VAR | FACE → masqued | Variable update from face |
| 24 | FACE_LOG | FACE → masqued | Diagnostic log |
| 30 | INIT | masqued → FACE | Session ID + masqued URI |
| 31 | NEW_SURFACE | masqued → FACE | Widget tree for surface |
| 32 | CLOSE_SURFACE | masqued → FACE | Tear down surface |
| 33 | VAR_SET | masqued → FACE | Variable update from app |
| 34 | SIGNAL | masqued → FACE | Signal from app |

## Session Lifecycle

```
INIT → WAITING_FACE → WAITING_READY → RUNNING → DEAD
```

Each session is non-blocking, driven by IPC events. Timeouts protect against:
- FACE never sending FACE_HELLO (5s default)
- FACE never sending FACE_READY (5s default)

## FACE Management

- One FACE process per face type (e.g. "veneer")
- Shared across multiple app sessions
- `ref_count` tracks usage — killed when last app disconnects
- FACE crash → all sessions using it get FACE_CRASHED notification

## Blueprint Pipeline

```
App sends blueprint text/name
  → masqued resolves (text direct, or DB lookup by app_name + bp_name)
  → masque_parse() — flat-array AST
  → masque_validate() — schema check
  → i18n_translate_tree() — @key replacement via store
  → masque_emit() — binary widget tree
  → NEW_SURFACE to FACE
```

## i18n

Module at `src/masqued/i18n/`:

| File | Purpose |
|------|---------|
| `i18n.h/c` | Translation engine — wraps store, provides lookup API |
| `import.h/c` | Import/export `.i18n` files, UTF-8 validation |
| `main.c` | CLI tool (`masque-i18n`) for batch import/export |

### i18n.c — Translation engine

- `i18n_create(store)` — create with store reference
- `i18n_set_target_lang()` — set target language
- `i18n_translate_tree()` — translate blueprint in-place
- Lookup order: i18n symbols → direct translations → fallback to source
- Plural: COALESCE query fetches both `key` and `key+` forms, engine picks by count

### import.c — File import

- `i18n_import_file(store, path, lang)` — parse `.i18n` file into store
- `i18n_import_zip(store, path)` — extract and import from `.i18nz` archive
- Section-aware: `[locale]` → `locale_config` table, `[translations]` → `i18n` table
- UTF-8 validation on all input
- `=` operator: plain translation (base/singular)
- `+=` operator: irregular plural form (stored as `key+`)

### File naming convention

- Base language: `xx` (e.g., `en`)
- Regional variant: `xx-YY` (e.g., `en-GB`, `fr-CA`)
- Unofficial variant: `xx.name` (e.g., `en.pirate`, `ja.chainsaw`)
- Extensions: `.i18n` (plain text), `.i18nz` (zipped archive)

## Admin

Admin apps connect via BIND like any app. The only difference is config whitelist grants permission to send CMD_* messages:

| Command | Purpose |
|---------|---------|
| CMD_ADD_BLUEPRINT | Register blueprint in DB |
| CMD_REMOVE_BLUEPRINT | Remove blueprint |
| CMD_SAVE_BLUEPRINT | Save blueprint text to disk + DB |
| CMD_ADD_FACADE | Register facade binary |
| CMD_REMOVE_FACADE | Remove facade |
| CMD_SET_DEFAULT_FACADE | Set default facade |
| CMD_SET_PREF | Set user preference |
| CMD_REGISTER_LOGIC | Register logic→blueprint→facade mapping |
| CMD_REMOVE_LOGIC | Remove logic registration |
| CMD_ADD_TRANSLATION | Add translation string |
| CMD_SET_LANGUAGE | Set facade language |

## Files

```
src/masqued/
├── masqued.h          # Types, message constants, API
├── masqued.c          # Main loop, BIND/FACE sockets, event dispatch
├── main.c             # Entry point, config, signal handling, log file
├── internal.h         # Shared utilities
├── session.c          # Session lifecycle, FACE mgmt, calls blueprint module
├── admin.c            # CMD_* handlers
├── spawn.h/c          # FACE process spawning via posix_spawn
├── blueprint/         # Blueprint resolution module
│   ├── blueprint.h    # bp_resolve(), bp_compute_identity(), bp_app_facade()
│   ├── blueprint.c    # Identity hash, DB/filesystem pipeline, file I/O
│   └── plan.md
├── i18n/              # i18n translation module
│   ├── i18n.h/c       # Translation engine
│   ├── import.h/c     # .i18n file import/export
│   └── main.c         # masque-i18n CLI tool
├── parse/             # Blueprint parser (already built)
├── store/             # SQLite store (already built)
└── Makefile

src/bind/              # libmasque-bind.so (app-facing)
src/face/              # libmasque-face.so (facade-facing)
src/com/               # libipc.a (IPC library)
src/config/            # INI config parser

tests/facebind/        # Integration test (masqued ↔ mock_face ↔ app)
├── test_bind_face.c   # Driver: starts masqued, connects as app
├── mock_face.c        # Minimal face process (posix_spawn'd by masqued)
└── Makefile
```



