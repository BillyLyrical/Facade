# Actual Command Flows and State Machines

What the code actually does. Derived from source, not from plans.

---

## Wire Protocol

4-byte small header: `[cmd:u8][session:u16][surface:u8]`. Negative cmd byte = expanded
16-byte header (stubbed — logs warning and drops). CMD_COUNT = 0x73.

### Surface identity (Topology A) — session-scoped, never global

**A surface is “window K of session S”, not a system-wide object.**

| Field | Meaning |
|-------|---------|
| `session:u16` | facaded session (one app connection / one `HELLO`) |
| `surface:u8` | **That session’s** window index (1..255) |

Rules (normative):

1. **No global surface id.** Never allocate, compare, or route on a
   process-wide surface number. `next_surface_id` style globals are a
   design error — they leak broker allocation into the protocol and
   mis-deliver when two apps both have a “surface 1”.
2. **Apps:** the connection *is* the session. `surface` is local to the
   app. Multi-window apps use 1, 2, 3… — those numbers mean nothing
   outside that session.
3. **Faces:** a mature install uses **one face for most/all apps**. That
   face hosts many sessions at once (busy desktop). Every face-side map
   and callback keys on **`(session, surface)`**, never `surface` alone.
   u8 stays correct as a *per-session* index; it is far too small as a
   flat face-wide or global id.
4. **`FACE_READY` / `NEW_SURFACE` / `CLOSE` / vars / signals** name a
   window with the pair. Broker lookup is `(session, surface)` → the
   surface object under that session.
5. **`OK_SURFACE` routes by session** (the app connection), then carries
   the session-local `surface` byte. Delivery to the wrong app is always
   a bug.
6. Face spawn `--session-id` is only “which session asked for this face
   process”. It is **not** the owner of later `FACE_REUSE` surfaces.

This is why countdown can have two windows and visage one at the same
time without id collisions: countdown is e.g. `(s1,1)`, `(s1,2)` and
visage is `(s2,1)`.

### Load cases (design for both)

| Case | Shape | What the face holds |
|------|--------|---------------------|
| **Monoculture** | One face type for most/all apps; busy desktop | One process, **many sessions**, many windows — table keyed `(session,surface)` can be large (dozens of apps × several windows) |
| **Plethora of faces** | User installs and runs many face types (veneer, flint, dandy, third-party) | **Many face processes**, each with a **sparse** set of `(session,surface)` pairs it currently renders |

Implications:

1. **Face type is not part of window identity.** A window stays `(session,
   surface)` when the user swaps faces (`CMD_SWITCH_FACE` / visage Try).
   The face process is an interchangeable renderer, not an owner.
2. **Each face process maps only the pairs it serves.** Same keying rules
   everywhere; a face with one session still uses `(session, surface)`, so
   FACE_REUSE and “lots of faces” do not need different maps.
3. **Do not give each face its own surface counter.** That re-creates
   global-id bugs *inside* each process and breaks multi-session faces.
4. **Broker routes by session** (which app connection) **and names the
   window** with the session-local `surface` byte. Which face is
   attached is a property of that window’s current renderer, looked up
   separately (face handle / face_type).

### Command Map

| Range | Set | First | Last | Count |
|-------|-----|-------|------|-------|
| 0x00–0x02 | System | HELLO | SHUTDOWN | 3 |
| 0x03–0x06 | Cross-app | CROSSAPP_CONNECT | CROSSAPP_SIGNAL | 4 |
| 0x10–0x1A | OK/Ack | OK | ERROR_SPAWN | 11 |
| 0x20–0x2A | Face | FACE_HELLO | FACE_RELEASE | 11 |
| 0x30–0x3B | Surface | NEW_SURFACE | HIDE_SURFACE | 12 |
| 0x40–0x43 | Var | VAR_SET | VAR_LIST | 4 |
| 0x44–0x58 | Admin | ADD_BLUEPRINT | SET_I18N | 21 |
| 0x59–0x5A | Signal | SIGNAL_SEND | SIGNAL | 2 |
| 0x60 | Config | CONFIG | | 1 |
| 0x61–0x6B | State | STATE_ACK | STATE_VARS | 11 |
| 0x70–0x71 | Blueprint | SEND_BLUEPRINT | USE_BLUEPRINT | 2 |

---

## State Machines

### facaded surface_state_t (facaded.h:18–26)

Eight states. One per surface (window). The central lifecycle tracker.

```
SURFACE_INIT             Allocated, no face assigned yet
SURFACE_WAITING_FACE     Face process not yet connected (spawned or spawning)
SURFACE_WAITING_READY    Face connected, waiting for FACE_READY after tree render
SURFACE_RUNNING          Face rendered tree, app connected — normal operation
SURFACE_CLOSING          Face sent CMD_CLOSE, waiting for app decision (5s deadline)
SURFACE_REOPEN_PROMPT    App countermanded close; viewer shows Because prompt
SURFACE_REPLACING        Hot-reload / face-swap cutover in flight
SURFACE_DEAD             Terminal — slot reusable
```

#### Transitions (imperative, not table-driven)

```
INIT ─────────────────────────────────────────────────────────┐
  │ REGISTER handler (session.c:256)                          │
  │   if face exists: → WAITING_READY (ref_count++)           │
  │   if spawning:    → WAITING_FACE                          │
  ▼                                                           │
WAITING_FACE                                                  │
  │ FACE_HELLO handler (face_handlers.c:135)                  │
  │   → WAITING_READY                                         │
  │ FACE_DISCONNECT handler (face_handlers.c:68)              │
  │   if RUNNING surface using this face:                     │
  │     → WAITING_FACE (respawn)                              │
  │   else:                                                   │
  │     → DEAD                                                │
  ▼                                                           │
WAITING_READY                                                 │
  │ FACE_READY handler (face_handlers.c:200)                  │
  │   → RUNNING                                               │
  │ FACE_DISCONNECT handler                                   │
  │   → DEAD (not running yet, no respawn)                    │
  ▼                                                           │
RUNNING                                                       │
  │ FACE_CLOSE handler (face_handlers.c:256)                  │
  │   → CLOSING (close_deadline = now + 5)                    │
  │ FACE_DISCONNECT handler (face_handlers.c:64)              │
  │   → WAITING_FACE (respawn)                                │
  │ QUIT handler (session.c:318)                              │
  │   → DEAD (after sending CMD_CLOSE to face)                │
  │ DISCONNECT handler (session.c:365)                        │
  │   → DEAD (after sending CMD_CLOSE to face)                │
  │ CLOSE_SURFACE handler (session.c:412)                     │
  │   → DEAD (after forwarding CMD_CLOSE to face)             │
  ▼                                                           │
CLOSING                                                       │
  │ QUIT handler (session.c:314)                              │
  │   → DEAD (after sending CLOSE_ACK to face)                │
  │ DISCONNECT handler (session.c:361)                        │
  │   → DEAD (after sending CLOSE_ACK to face)                │
  │ CLOSE_TIMEOUT in poll loop (facaded.c:349)                │
  │   → DEAD (after 5s, force CLOSE_ACK)                      │
  │ FACE_DISCONNECT handler (face_handlers.c:58)              │
  │   → DEAD (not respawning)                                 │
  ▼                                                           │
DEAD ─────────────────────────────────────────────────────────┘
  (surface_free() memset + state=DEAD, slot reusable)
```

### bind_state_t (bind_internal.h:44–50)

Five states. App-side connection state. Lives in `facade_bind_t.state`.

```
BIND_CONNECTING     facade_bind_connect() called
BIND_WAITING_FACE   CMD_HELLO sent, awaiting OK_HELLO
BIND_WAITING_READY  OK_HELLO received (session_id stored)
BIND_RUNNING        OK_SURFACE received, connected to face
BIND_DEAD           FACE_CRASHED received
```

#### Transitions

```
CONNECTING
  │ facade_bind_hello() (bind.c:331)
  │   → WAITING_FACE
  ▼
WAITING_FACE
  │ CMD_OK_HELLO received (bind_recv.c:182)
  │   → WAITING_READY
  ▼
WAITING_READY
  │ CMD_OK_SURFACE received → auto_connect_face() (bind_recv.c:128)
  │   → RUNNING
  ▼
RUNNING
  │ CMD_FACE_CRASHED received (bind_recv.c:227)
  │   → DEAD
  │ CMD_OK_SURFACE (existing surface reconnect)
  │   (stays RUNNING, replays var_cache)
  ▼
DEAD
```

### Face state machine (face_internal.h)

Table-driven via `sm_t sm` field. States: DEAD → WAITING → READY → RENDERING → CLOSING.
Events: INIT, NEW_SURFACE, READY, CLOSE, CLOSE_ACK, CONFIG, DISCONNECT.

```
face_table[FACE_SM_DEAD][FACE_SM_EV_INIT]         = { face_on_init,     FACE_SM_WAITING }
face_table[FACE_SM_WAITING][FACE_SM_EV_READY]      = { face_on_ready,    FACE_SM_READY }
face_table[FACE_SM_READY][FACE_SM_EV_NEW_SURFACE]  = { face_on_new_surface, FACE_SM_RENDERING }
face_table[FACE_SM_RENDERING][FACE_SM_EV_CLOSE]    = { face_on_close,    FACE_SM_CLOSING }
face_table[FACE_SM_RENDERING][FACE_SM_EV_CONFIG]   = { face_on_config,   FACE_SM_RENDERING }
face_table[FACE_SM_RENDERING][FACE_SM_EV_DISCONNECT] = { face_on_disconnect, FACE_SM_DEAD }
face_table[FACE_SM_CLOSING][FACE_SM_EV_CLOSE_ACK]  = { face_on_ack,     FACE_SM_DEAD }
face_table[FACE_SM_CLOSING][FACE_SM_EV_DISCONNECT] = { face_on_disconnect, FACE_SM_DEAD }
```

See `doc/states.md` for full transition tables and handler descriptions.

---

## Command Dispatch

### facaded (facaded.c)

Three jump tables, all `cmd_handler_t` type:

```c
typedef int (*cmd_handler_t)(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len);
```

**bind_handlers[CMD_COUNT]** — BIND socket (facaded.c:144–156):
```
CMD_HELLO, CMD_QUIT, CMD_SHUTDOWN, CMD_SEND_BLUEPRINT, CMD_USE_BLUEPRINT,
CMD_REGISTER, CMD_CLOSE, CMD_CROSSAPP_CONNECT/VAR_GET/VAR_SET/SIGNAL
```

**face_handlers[CMD_COUNT]** — FACE socket (facaded.c:184–188):
```
CMD_FACE_HELLO, CMD_FACE_READY, CMD_CLOSE
```

**admin_handlers[CMD_COUNT]** — Admin commands (admin_cmd.c:621–661):
```
CMD_ADD_BLUEPRINT through CMD_DECLARE_ACCEPTED (0x44–0x56)
```

**state_handlers[CMD_COUNT]** — State queries (admin_state.c:335):
```
CMD_STATE_ACK through CMD_STATE_VARS (0x61–0x6B)
```

Dispatch logic (facaded.c:407–420):
1. Admin/state range check → `admin_handle()`
2. Else if `cmd >= CMD_COUNT || !bind_handlers[cmd]` → warn and drop
3. Else → `bind_handlers[cmd](...)`

Face dispatch (facaded.c:455–462): same pattern with `face_handlers[]`.

### bind library (bind_recv.c)

`bind_recv_one()` dispatches by source:

**From FACADED** (`src == b->conn`): switch on cmd (bind_recv.c:178–317):
- CMD_OK_HELLO → store session_id, → WAITING_READY
- CMD_OK_SURFACE → auto_connect_face or reconnect existing
- CMD_FACE_CRASHED → → DEAD, call on_face_crashed
- CMD_ERROR → log, return ERR_PROTO
- CMD_FACE_SIGNAL → dispatch_signal()
- CMD_FACE_VAR → dispatch_var()
- CMD_LAST_SURFACE → deprecated alias; same handler as CMD_SURFACE_CLOSED
- CMD_SURFACE_CLOSED → call on_surface_closed callback
- CMD_STATE_* → call on_state callback
- CMD_CROSSAPP_* → call on_crossapp callback

**From FACE** (`src != b->conn`): switch on cmd (bind_recv.c:319–338):
- CMD_FACE_SIGNAL → dispatch_signal()
- CMD_FACE_VAR → dispatch_var()
- CMD_CAPTURE_IMAGE → call on_capture callback

### face library (face_cmd.c)

`dispatch_cmd()` switch (face_cmd.c:221–265):
- CMD_NEW_SURFACE → dispatch_surface() → parse tree, fire on_widget/on_prop/on_bind/on_done, set tree_received=1
- CMD_CLOSE → dispatch_surface() → fire on_close, mark surface inactive
- CMD_CLOSE_ACK → dispatch_surface() → fire on_close_ack
- CMD_VAR_SET → dispatch_var() → hash lookup, fire on_var
- CMD_SIGNAL_SEND → dispatch_signal() → fire on_signal
- CMD_CONFIG → fire on_config with dialect + content
- CMD_CAPTURE_REQUEST → fire on_capture or send empty CAPTURE_IMAGE

`dispatch_app()` in face_data.c handles app→face data channel:
- CMD_FACE_SIGNAL → fire on_signal
- CMD_FACE_VAR → hash lookup, fire on_var

---

## Command Flows

### Happy path: App launch → window visible

```
APP                         FACADED                     FACE
 │                            │                           │
 │── HELLO(app_name, flags) ──→│                           │
 │                            │ session_alloc()            │
 │                            │ → session                  │
 │←── OK_HELLO(session_id) ───│                           │
 │                            │                           │
 │── REGISTER(blueprint) ─────→│                           │
 │                            │ surface_alloc() → INIT    │
 │                            │ → WAITING_FACE             │
 │                            │ facade_spawn_face()        │
 │                            │                           │
 │                            │←── FACE_HELLO(sid, uri) ──│
 │                            │ → WAITING_READY            │
 │                            │ resolve_and_send_surface() │
 │                            │   bp_resolve → facade_parse│
 │                            │   → expand_macros → validate│
 │                            │   → i18n → facade_emit     │
 │                            │                           │
 │                            │── NEW_SURFACE(style+tree) ─→│
 │                            │                           │ face_parse_tree()
 │                            │                           │ on_widget/on_prop/on_bind
 │                            │                           │ on_done → tree_received=1
 │                            │                           │
 │                            │←── FACE_READY(surface_id) ─│
 │                            │ → RUNNING                  │
 │                            │                           │
 │←── OK_SURFACE(face_uri) ───│                           │
 │                            │                           │
 │═══ ipc_client_connect(face_uri) ════════════════════════│
 │                            │                           │
 │         (app ↔ face: signals, vars — direct)            │
```

### Blueprint hot-reload (app switches blueprint)

```
APP                         FACADED                     FACE
 │                            │                           │
 │── CLOSE(surface_id) ───────→│                           │
 │                            │── CLOSE(surface_id) ──────→│
 │                            │                           │ on_close()
 │                            │                           │ surface inactive
 │                            │                           │
 │── REGISTER(new_blueprint) ─→│                           │
 │                            │ surface reused (INIT)      │
 │                            │ → WAITING_READY (face exists, ref_count++)
 │                            │ resolve_and_send_surface() │
 │                            │                           │
 │                            │── NEW_SURFACE(style+tree) ─→│
 │                            │                           │ face_parse_tree()
 │                            │                           │
 │                            │←── FACE_READY ─────────────│
 │                            │ → RUNNING                  │
 │                            │                           │
 │←── OK_SURFACE(face_uri) ───│                           │
```

### Three-body close protocol (face wants to close)

```
FACE                      FACADED                     APP
 │                            │                          │
 │── CMD_CLOSE(surface_id) ──→│                          │
 │                            │ → CLOSING                │
 │                            │   close_deadline = +5s   │
 │                            │                          │
 │                            │── SURFACE_CLOSED(reason, remaining, text) ──→│
 │                            │                          │ on_surface_closed callback
 │                            │                          │ App decides: quit or reopen?
 │                            │                          │
 │  ┌─── App sends QUIT ──────│←─────────────────────────│
 │  │                         │                          │
 │  │  facaded_handle_quit(): │                          │
 │  │  CLOSING → send         │                          │
 │  │  CLOSE_ACK to face      │                          │
 │  │  ref_count--            │                          │
 │  │  surface_free() → DEAD  │                          │
 │  │                         │                          │
 │←── CMD_CLOSE_ACK ──────────│                          │
 │  (face exits)              │                          │
 │                            │                          │
 │  ┌─── App sends REGISTER ──│←─────────────────────────│
 │  │                         │                          │
 │  │  surface reused (INIT)  │                          │
 │  │  → WAITING_READY        │                          │
 │  │  resolve_and_send_surface│                         │
 │  │                         │                          │
 │←── NEW_SURFACE(tree) ──────│                          │
 │  (face renders new tree)   │                          │
 │── FACE_READY ─────────────→│                          │
 │                            │ → RUNNING                │
 │                            │── OK_SURFACE ────────────→│
```

### Close timeout (app doesn't respond in 5s)

```
FACADED poll loop checks every iteration:
  if state == SURFACE_CLOSING && now >= close_deadline:
    send CMD_CLOSE_ACK to face
    ref_count--
    if ref_count == 0: kill_deadline = now + 20
    state = DEAD
```

### App crash / disconnect

```
APP                         FACADED                     FACE
 │ (process dies)            │                           │
 │                            │ IPC_EVENT_DISCONNECT      │
 │                            │                           │
 │                            │ for each surface:         │
 │                            │   CLOSING → DEAD          │
 │                            │   RUNNING → send CLOSE    │
 │                            │     ref_count--           │
 │                            │     if 0: kill_deadline=+20│
 │                            │   surface_free()          │
 │                            │                           │
 │                            │ session_free()            │
```

### Face crash / disconnect

```
FACE                      FACADED                     APP
 │ (process dies)           │                           │
 │                           │ IPC_EVENT_DISCONNECT      │
 │                           │                           │
 │                           │ cleanup dead face entry   │
 │                           │ (BEFORE respawn — prevents│
 │                           │  infinite respawn loop)   │
 │                           │                           │
 │                           │ for each surface:         │
 │                           │   CLOSING → DEAD          │
 │                           │   RUNNING → respawn:      │
 │                           │     state = WAITING_FACE  │
 │                           │     facade_spawn_face()   │
 │                           │   other → FACE_CRASHED    │
 │                           │                           │
 │                           │── CMD_FACE_CRASHED ──────→│
 │                           │   (if respawn failed      │
 │                           │    or not RUNNING)        │
 │                           │                           │
 │                           │   (new face connects)     │
 │                           │←── FACE_HELLO ────────────│
 │                           │ → WAITING_READY            │
 │                           │── NEW_SURFACE(tree) ──────→│
 │                           │←── FACE_READY ─────────────│
 │                           │ → RUNNING                  │
 │                           │── OK_SURFACE(uri) ────────→│
```

### Window capture (direct app↔face)

```
APP                                                 FACE
 │                                                    │
 │── CMD_CAPTURE_REQUEST(surface_id, no payload) ────→│
 │                                                    │ on_capture callback
 │                                                    │ (veneer: gdk_pixbuf, flint: FLTK)
 │←── CMD_CAPTURE_IMAGE(u32 png_len, u8[] png) ──────│
 │   (png_len=0 = unsupported/error)                  │
```

No facaded relay. Same channel as signals and vars.

### Cross-app communication (facaded relay)

```
APP_A                      FACADED                     APP_B
 │                            │                          │
 │── DECLARE_EXPOSED(vars) ──→│                          │
 │── DECLARE_ACCEPTED(vars) ─→│                          │
 │                            │                          │
 │── CROSSAPP_CONNECT(target_session) ──→│               │
 │                            │── CROSSAPP_CONNECT ─────→│
 │                            │                          │
 │── CROSSAPP_VAR_SET(var, val) ────────→│               │
 │                            │── CROSSAPP_VAR_SET ─────→│
 │                            │                          │
 │←── CROSSAPP_SIGNAL(name, val) ────────│               │
 │                            │←── CROSSAPP_SIGNAL ──────│
```

All cross-app messages route through facaded. Source session identified by IPC handle,
target by session_id in the wire header.

### Admin commands (groucho → facaded)

```
ADMIN_APP                  FACADED
 │                            │
 │── CMD_ADD_BLUEPRINT ──────→│  → STATE_ACK
 │── CMD_REMOVE_BLUEPRINT ───→│  → STATE_ACK
 │── CMD_SET_PREF ───────────→│  → STATE_ACK
 │── CMD_SET_FONT ───────────→│  → STATE_ACK
 │── CMD_SWITCH_FACE ────────→│  → STATE_ACK (+ face swap for RUNNING surfaces)
 │── CMD_RELOAD_BLUEPRINT ───→│  → STATE_ACK (+ re-parse + NEW_SURFACE to face)
 │                            │
 │── CMD_STATE_BLUEPRINTS ───→│  → STATE_BLUEPRINTS(data)
 │── CMD_STATE_FACES ────────→│  → STATE_FACES(data)
 │── CMD_STATE_FONTS ────────→│  → STATE_FONTS(data)
 │── CMD_STATE_SESSIONS ─────→│  → STATE_SESSIONS(data)
```

---

## Face spawn and kill

### Spawn (spawn.c:74–125)

`facade_spawn_face()`:
1. Resolve face binary: path literal, DB lookup, or error
2. Build argv: `face --facaded-socket <uri> --session-id <id>`
3. Find or allocate `facade_face_t` entry
4. `posix_spawn()` the face process
5. Store pid and face_idx in surface

### Kill (spawn.c:129–142)

Non-blocking delayed kill:
1. When `ref_count` hits 0, set `kill_deadline = now + 20`
2. Each poll iteration checks `kill_deadline`: if expired, `SIGKILL` + zero the face entry
3. `SIGTERM` is NOT used for delayed kill — only `SIGKILL` after deadline

---

## Event loop (facaded_poll)

```
facaded_poll(m, timeout_ms):
  1. poll(BIND, FACE, QUIC) fds

  2. Check SURFACE_CLOSING timeouts (5s):
     for each surface in CLOSING state:
       if now >= close_deadline:
         send CLOSE_ACK to face
         ref_count--
         state = DEAD

  3. Check pending face kills (20s):
     for each face with kill_deadline > 0:
       if now >= kill_deadline:
         SIGKILL + zero entry

  4. Process BIND events:
     CONNECT    → log
     DISCONNECT → facaded_handle_disconnect()
     MSG        → parse header → admin or bind_handlers[cmd]

  5. Process FACE events:
     CONNECT    → log
     DISCONNECT → facaded_handle_face_disconnect()
     MSG        → parse header → face_handlers[cmd]

  6. Process QUIC events: same as FACE (same wire protocol)
```

---

## Table-Driven State Machines (Implemented)

Three state machines with 2D transition tables: `[state][event] → {handler, next_state}`.
NULL entries = invalid transitions (logged and rejected). Implemented in `sm.h/sm.c`.

```c
typedef struct {
    sm_handler_t fn;   // NULL = invalid transition
    uint8_t      next;
} sm_transition_t;
```

**FACE state machine** (5 states): DEAD → WAITING → READY → RENDERING → CLOSING
- Table in `face_cmd.c`, routed through `sm_run()` in `drain_cmd()`

**BIND state machine** (5 states): DEAD → WAITING_HELLO → WAITING_READY → RUNNING → CRASHED
- Table in `bind_recv.c`, routed through `sm_run()` in `bind_recv_one()`

**SURFACE state machine** (6 states): INIT → WAITING_FACE → WAITING_READY → RUNNING → CLOSING → DEAD
- Table in `session.c`, routed through `sm_run()` in handlers and poll loop

Invalid transitions (NULL handler) are logged and ignored. No crash,
no state corruption. See `doc/states.md` for full tables.

---

## Key invariants

- **Single-threaded**: facaded is a single-threaded event loop with `poll()`. No blocking.
- **Ref-counted faces**: `facade_face_t.ref_count` tracks how many surfaces share a face.
  When 0, face is killed after 20s deadline.
- **State-before-attempt**: mark intended state BEFORE operation. Roll back on failure.
- **Face cleanup before respawn**: dead face entry is zeroed BEFORE spawning replacement
  to prevent `face_find()` from reusing stale entry (infinite respawn loop).
- **Reload guard**: `b->reloading` flag suppresses FACE_CRASHED and SURFACE_CLOSED (incl. deprecated LAST_SURFACE) during
  `facade_bind_reload()`. Cleared on next CMD_OK_SURFACE.
- **Var cache replay**: on face reconnect, app replays cached var values to restore state.
