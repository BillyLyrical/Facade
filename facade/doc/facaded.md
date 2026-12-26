# facaded — Reference Broker Daemon

## Overview

facaded is the reference broker for the Facade system. It manages connections
between apps and faces, parses blueprints, and handles session lifecycle.

**facaded is the sole owner of the database and config.** No other process
reads/writes them directly.

## Architecture

```
                        ┌───────────────────────────────┐
                        │         facaded               │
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
              │ (veneer)│   │(flintlock) │   │(veneer) │
              └────┬────┘   └────┬────┘   └────┬────┘
                   │             │             │
              App A connects  App B connects  App C connects
              directly to     directly to     directly to
              FACE 1          FACE 2          FACE 3
```

**Key points:**
- facaded has 2 UDS sockets: BIND (for apps) and FACE (for faces)
- After setup, facaded steps aside — apps talk directly to faces
- One FACE process can serve multiple apps (multiple surfaces)
- Admin apps connect via BIND — config whitelist grants CMD_* permission

## Running

systemd (production):
```bash
systemctl --user enable --now facaded
```

facaderade script (development):
```bash
~/.facade/facaderade start|stop|restart|status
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
listen = /path/to/facaded.sock   # BIND socket path
face_listen = /path/to/face.sock # FACE socket path
db_path = /path/to/store.db      # SQLite database
blueprint_dir = /path/to/bps     # Blueprint file directory
```

Config file: `~/.facade/config` (INI format, defaults if missing).

## IPC Flow

```
1. facaded starts
   bind(~/.facade/sock/facaded.sock)  [BIND socket]
   bind(~/.facade/sock/face.sock)    [FACE socket]

2. App starts
   App → facaded : HELLO(App name, flags)
   facaded → App : OK_HELLO(Session id)
   App → facaded : REGISTER(Blueprint name/text)

3. FACE spawned (or reused)
   facaded spawns FACE process
   FACE → facaded : FACE_HELLO(Session id, FACE Socket URI)

4. Blueprint pipeline
   facaded: parse → validate → i18n translate → emit
   facaded → FACE : NEW_SURFACE((session, surface), Widget tree)
   FACE → facaded : FACE_READY((session, surface))

5. Handoff
   facaded → App : OK_SURFACE(local surface id, FACE Socket URI)
   App connects directly to FACE
   App ↔ FACE communicate directly (facaded steps aside)
```

## Message Protocol

**Source of truth:** `facade/src/com/wire.h` (hex opcodes below).
Small header: `[cmd:u8][session:u16][surface:u8]` (4 bytes).
Strings on the wire: `[uint16 len][bytes]`.

### BIND socket (App ↔ facaded)

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 0x00 | HELLO | App → broker | Identify app + flags (`HELLO_FLAG_ADMIN`) |
| 0x01 | QUIT | App → broker | Close session + all surfaces |
| 0x02 | SHUTDOWN | App → broker | Request broker shutdown (testing) |
| 0x35 | REGISTER | App → broker | Blueprint + create surface |
| 0x37 | SURFACE_CLOSED | Broker → App | reason, remaining, Because text |
| 0x38 | REOPEN_REQUEST | App → broker | Countermand close (Because text) |
| 0x12 | OK_HELLO | Broker → App | Session ID assigned |
| 0x13 | OK_SURFACE | Broker → App | Surface ready + face URI (+ reason) — app reconnects to new face (swap/reload) |
| 0x11 | ERROR | Broker → App | Error message |
| 0x18–0x1A | ERROR_* | Broker → App | DENIED / PARSE / SPAWN |
| 0x25 | FACE_CRASHED | Broker → App | Face process died |
| 0x03–0x06 | — | unassigned | (were CROSSAPP_*; removed) |
| 0x44–0x58 | CMD_* | Admin → broker | DB management + surface control |
| 0x61–0x6B | STATE_* | Broker → Admin | DB / session state responses |

There is no separate “RECONNECT” opcode: after a face swap the app gets
another `OK_SURFACE` with the new face URI and reconnects (var cache replays).

### FACE socket (FACE ↔ facaded)

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 0x20 | FACE_HELLO | Face → broker | session_id + listen URI (+ style dialects) |
| 0x21 | FACE_READY | Face → broker | Tree built; surface → RUNNING |
| 0x22 | FACE_SIGNAL | Face → broker | (data path; usually app↔face direct) |
| 0x23 | FACE_VAR | Face → broker | (data path; usually app↔face direct) |
| 0x24 | FACE_LOG | Face → broker | Face log line |
| 0x25 | FACE_CRASHED | Broker → App | (also used on bind path) |
| 0x26 | CAPTURE_REQUEST | Broker → face | PNG capture for a surface |
| 0x27 | CAPTURE_IMAGE | Face → broker | PNG bytes, or `len=0` unsupported |
| 0x28 | FACE_SESSIONS | Face → broker | List sessions + per-surface seat info |
| 0x29 | FACE_ATTACH | Face → broker | TAKE/GIVEN/OBSERVE (option B; OBSERVE reserved) |
| 0x2A | FACE_RELEASE | Face → broker | Hand seat back → REPLACE spawn of prev face |
| 0x30 | NEW_SURFACE | Broker → face | Widget tree (+ style) |
| 0x31 | CLOSE | Bidirectional | Destroy surface (reason on face→broker) |
| 0x32 | CLOSE_ACK | Broker → face | Final destroy confirm |
| 0x34 | SURFACE_GONE | Broker → face | Destroy after replace |
| 0x36 | INIT | Broker → face | Startup / attach prelude |
| 0x39 | PROMPT_REOPEN | Broker → face | Because dialog |
| 0x3A | REOPEN_RESULT | Face → broker | OK / force close |
| 0x3B | HIDE_SURFACE | Broker → face | Hide for reload/swap (do not destroy) |
| 0x40–0x43 | VAR_* | Bidirectional | Var set/get/list (post-handoff often direct) |
| 0x59–0x5A | SIGNAL_* | Bidirectional | Signal send |
| 0x60 | CONFIG | Broker → face | Stylesheet hot-reload (dialect + content); mtime watch or SET_STYLE push |

**Attach API (option B, implemented):** face-socket discover / take /
release — `FACE_SESSIONS` 0x28, `FACE_ATTACH` 0x29, `FACE_RELEASE` 0x2A.
Arms the same REPLACE path (no spawn on TAKE until FACE_HELLO). Draft
history and ctl mapping: `facade/doc/facade_ctl.md`. Not bind admin.

**FACE_HELLO is accepted only** when a surface is `WAITING_FACE` or
`REPLACING`. Becoming the seat is spawn (facaded) or that state machine —
not an arbitrary join of a `RUNNING` surface.

## Session Lifecycle

```
SURFACE_INIT → SURFACE_WAITING_FACE → SURFACE_WAITING_READY → SURFACE_RUNNING → SURFACE_DEAD
                                                                      ↓
                                                              SURFACE_CLOSING / REPLACING / REOPEN_PROMPT
                                                                      ↓
                                                                   SURFACE_DEAD
```

Eight states total (see `states.md` for full transition table). The linear path above is the happy path; CLOSING, REPLACING, and REOPEN_PROMPT are intermediate states during teardown, hot-reload/face-swap, and reopen prompts respectively.

## Three-body coordination (bind · broker · face)

Closing or swapping a window involves **three peers**: the app (bind),
facaded (broker), and the face. Historically each half-owned teardown —
app sent QUIT while the face sent CLOSE while the broker free’d the slot —
so order mattered and races leaked surfaces, zombies, or double-frees.

### Problem

| Symptom | Cause |
|---------|--------|
| Leaked surface / stuck `WAITING_*` | One party acted before the SM allowed it (e.g. app disconnect during spawn ignored) |
| Double teardown / use-after-free | Two paths both freed the surface (admin close vs SM vs face CLOSE) |
| Wrong reason to the app | Event name mixed with cause (`APP_DISCONNECT` logged as `APP_QUIT`) |
| Face respawn loops | Stale `faces[]` entry not cleared before `face_find` / spawn |
| Swap vs crash confusion | Crash reusing `switch_face_type` (swap-only) restored the wrong seat |

### Solution (V4 — as built)

Single owner of **effects**: the surface state machine + one teardown funnel.

```
lifecycle/surface_sm.c   # table; sm_run commits state before handler
lifecycle/teardown.c     # die / CLOSING entry effects only
lifecycle/replace.c      # reload + face-swap cutover (REPLACING)
lifecycle/crash.c        # FACE_DISCONNECT recovery (FACE_RESTARTED)
session/face_handlers.c  # FACE_HELLO / READY / CLOSE / disconnect → SM events
```

Rules that keep the three bodies from stepping on each other:

1. **SM owns transitions** — session code only selects events; handlers run effects after state is committed.
2. **One funnel for destroy** — app QUIT, app disconnect, admin close, face CLOSE all end in `teardown` / `APP_QUIT` (or prompt path), not parallel free paths.
3. **Hide-first + REPLACE** — hot reload / face swap: `HIDE_SURFACE` → new tree / new face → `SURFACE_GONE` on the old seat; app hears `OK_SURFACE` + reason, never raw mid-flight state.
4. **Swap ≠ crash** — `switch_face_type` is **swap only**. Crash uses `replace_reason = FACE_RESTARTED` and respawns the **current** face type.
5. **Reasons on the wire** — `CMD_SURFACE_CLOSED` / `OK_SURFACE` carry `REASON_*` so bind and faces do not guess why.
6. **Three-body close (user X)** — face `CLOSE` → broker `SURFACE_CLOSED` to app → app `QUIT` or `REOPEN_*` → broker `CLOSE_ACK` → face destroys. Silence = accept close (bind default).
7. **Timers on poll timeout** — `close_deadline` / `kill_deadline` run even when no socket events (previously zombies waited forever).
8. **Stale face entry zeroed before respawn** — avoids infinite `FACE_DISCONNECT` → spawn → zero → respawn loops.

Detail and test matrix: `lifecycle/About.md`, `states.md`.
Integration: `test/lifecycle/` (20/20).

### Attach API (implemented) must not reopen this

External face clients (`FACE_SESSIONS` / `FACE_ATTACH` / `FACE_RELEASE`,
0x28–0x2A) only **arm** the same REPLACE path:

- No second close/ready protocol for ctl  
- Bind still only sees `OK_SURFACE` / closed / vars  
- Disconnect ≠ release; release is explicit  
- Crash after take respawns current `face_type`; only release restores previous  
- One in-flight replace per surface  
- Pending TAKE hello (10s) falls back to spawn of current `face_type`

## FACE Management

- One FACE process per face type while `ref_count > 0` (e.g. "veneer")
- Shared across multiple app sessions via ref_count; keyed by `(session, surface)`
- FACE crash → automatic respawn; app gets `OK_SURFACE` with new URI when swapping
- `face_find` skips idle + `kill_pending` leftovers — never resurrect a dead seat
- facaded shutdown SIGTERMs live faces
- **Attach API (option B):** external face clients discover sessions and
  `take` / `release` without bind — `FACE_SESSIONS` / `FACE_ATTACH` /
  `FACE_RELEASE` (0x28–0x2A); see `facade/doc/facade_ctl.md`

## Blueprint Pipeline

```
App sends blueprint text/name
  → facaded resolves (text direct, or DB lookup)
  → facade_parse() — flat-array AST
  → facade_expand_macros() — parameter substitution
  → facade_validate() — schema check
  → i18n_translate_tree() — @key replacement
  → facade_emit() — binary widget tree
  → NEW_SURFACE to FACE
```

## Shared Libraries

### libfacade-bind.so (app-facing)

```c
facade_bind_t *facade_bind_connect(const char *facaded_uri);
int facade_bind_hello(facade_bind_t *b, const char *app_name, int is_admin);
int facade_bind_register(facade_bind_t *b, const char *bp);
int facade_bind_send_var_to(facade_bind_t *b, uint16_t surface_id, ...);
int facade_bind_close_surface(facade_bind_t *b, uint16_t surface_id);
int facade_bind_poll(facade_bind_t *b, int timeout_ms);
```

Windows are named `(session, surface)` — session-local surface index,
no global id. A face may host many sessions (and a user may run many
faces). See `actual_command_flow.md` / `spec/plan.md`.

Send-safe (send_lock + recv_lock; see `concurrency.md`). Multi-surface:
tracks multiple face connections with per-surface var cache.

### libfacade-face.so (face-facing)

```c
facade_face_conn_t *facade_face_connect(const char *facaded_uri, uint32_t session_id);
int facade_face_hello(facade_face_conn_t *f, const char *listen_uri);
int facade_face_on_close(facade_face_conn_t *f, face_close_fn fn, void *ud);
int facade_face_drain(facade_face_conn_t *f);
/* Attach API (0x28–0x2A) — sync helpers, status/FACADE_FACE_ERR_* */
int facade_face_query_sessions(facade_face_conn_t *f, facade_face_sessions_t *out);
int facade_face_attach(...);   /* TAKE/GIVEN/OBSERVE */
int facade_face_release(...);  /* seat hand-back → REPLACE spawn prev */
```

All callbacks receive `surface_id`. Close callback for hot reload.

## Admin Commands

Opcodes from `wire.h` (hex). Admin only after BIND `HELLO` with
`HELLO_FLAG_ADMIN` and allowlist in config.

| Opcode | Command | Purpose |
|--------|---------|---------|
| 0x44 | CMD_ADD_BLUEPRINT | Register blueprint |
| 0x45 | CMD_REMOVE_BLUEPRINT | Remove blueprint |
| 0x46 | CMD_SAVE_BLUEPRINT | Save blueprint to disk |
| 0x47 | CMD_ADD_FACE | Register face binary |
| 0x48 | CMD_REMOVE_FACE | Remove face |
| 0x49 | CMD_SET_DEFAULT_FACE | Set default face |
| 0x4A | CMD_SET_PREF | Set preference |
| 0x4B | CMD_REGISTER_LOGIC | Bind app → blueprint → face |
| 0x4C | CMD_REMOVE_LOGIC | Remove binding |
| 0x4D | CMD_ADD_TRANSLATION | Add i18n entry |
| 0x4E | CMD_SET_LANGUAGE | Set user language pack chain (payload = chain string, ≤6 packs; stored under `*`) |
| 0x4F | CMD_CLEAR_CACHE | Clear caches |
| 0x50 | CMD_IMPORT_I18N | Import .i18n files |
| 0x51 | CMD_SET_FONT | Set font preference |
| 0x52 | CMD_SWITCH_FACE | Swap surfaces to new face (`[face_type][app_filter]`) |
| 0x53 | CMD_RELOAD_BLUEPRINT | Re-parse and re-send trees |
| 0x54 | CMD_ADMIN_CLOSE_SURFACE | Forcibly close any surface |
| 0x55–0x56 | — | unassigned (were CMD_DECLARE_*) |
| 0x57 | CMD_SET_STYLE | Bind stylesheet (`[face_id][app_identity][path]`); writes style_prefs + pushes CMD_CONFIG to live matching surfaces |
| 0x58 | CMD_SET_I18N | Personal i18n override level 3 (`[app_identity][lang][key][value]`); empty identity = global, empty value = clear; re-emits matching surfaces |

State reads (same admin connection): `0x61` STATE_ACK … `0x6A` STATE_SESSIONS,
`0x6B` STATE_VARS. See `admin/plan.md`.

## Files

```
facade/src/broker/          # broker library (facaded links this)
├── facaded.h               # Types: facade_session_t, facade_surface_t, facade_face_t
├── facaded.c               # BIND + FACE listeners, dispatch, poll loop
├── main.c                  # Entry point, config, signal handling
├── internal.h              # Shared internals
├── spawn.h/c               # FACE process spawning via posix_spawn
├── session/
│   ├── session.h/.c        # Session lifecycle, HELLO/REGISTER, face_find
│   ├── face_handlers.c     # FACE_HELLO, FACE_READY, disconnect, crash recovery
│   ├── face_swap.c         # CMD_SWITCH_FACE → per-surface REPLACE
│   └── surface.c           # Blueprint pipeline (resolve → parse → emit → send)
├── lifecycle/              # surface SM, replace, crash, teardown
├── admin/                  # CMD_* / STATE_* (bind admin only)
├── blueprint/              # bp_resolve, bp_compute_identity
├── i18n/                   # Translation engine + file import
├── parse/                  # Blueprint parser + macro expansion
└── store/                  # SQLite store (facaded is sole owner)
```
