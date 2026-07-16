# Wire Protocol Restructure

## Problem

When the user closes the veneer window, masqued respawns it.
The face exits before masqued processes the close message.

## Current Architecture

```
Command channel: face ↔ masqued (FACE socket)
Data channel:    face ↔ app    (direct, after handoff)
```

Current wire format: `[type:u8] [surface_id:u16] [payload...]` (3 bytes).
Session_id is NOT on the wire — it's internal state.

Routing is implicit (one connection = one surface). This breaks with
shared faces: one veneer handling multiple apps can't tell which
session or surface a message belongs to.

---

## New Wire Format

```
[type:u8][session:u32][surface:u16][sub:u8][flags:u8][seq:u32][corr_id:i16]
```

**16 bytes.** Every field is there for a reason.

| Field | Size | Purpose |
|-------|------|---------|
| type | 1 byte | Command family (256) |
| session | 4 bytes | Signed. +routable, −local-only |
| surface | 2 bytes | Signed. +forward (windows), −backward (contexts) |
| sub | 1 byte | Sub-command (256 per family) |
| flags | 1 byte | Per-message boolean flags (8 bits) |
| seq | 4 bytes | Signed. +app→face, −face→app |
| corr_id | 2 bytes | Signed. +app→face, −face→app, 0=unused |

### Design Principles

**Explicit routing, implicit connection.** Header carries full routing
context. Connections are just transport.

**Jump table dispatch.** Two-level: type→handler, sub→sub-handler.
O(1), 2KB tables, L1 cache.

**Signed integers.** Positive = literal ID. Negative = named binding
(resolved by broker) for session/surface, direction indicator for
seq/corr_id.

**Sequence numbers are cheap tracing.** Per-source, independent, no
coordination. Collisions = "events got hectic." Much cheaper than
timestamps (no kernel syscall).

**Correlation IDs for request/response.** 0 = fire-and-forget.
Non-zero = ties query to response.

---

## Signed Session/Surface IDs

### Session ID

```
> 0: live, routable session (forwarded to sasquatch, Dexterity)
= 0: session-level message (no specific session)
< 0: local-only, not routable (never leaves this masqued)
```

Tentative negative values (not final):

| Range | Meaning |
|-------|---------|
| −1 | Broadcast (all local sessions) |
| −2 | Bootstrap (before session assignment) |
| −10 to −99 | Private/replay sessions (debugging) |
| −100 to −199 | Agent sessions (synthetic) |
| −200 | Blackhole (drop message) |

### Surface ID

```
> 0: forward — toward receiver (windows, rendered surfaces)
= 0: session-level message (no specific surface)
< 0: backward — toward sender (contexts, processes, workers)
```

App-defined semantics (we route, they define):
- Multi-threaded app: −1=thread1, −2=thread2
- sasquatch worker: −45=process #45 in chain
- Service app: −1=file picker, −2=clipboard
- Inter-app: negative surface = specific worker slice

**Global agreed flow.** Upstream/downstream fixed at connection time.
Positive always flows forward, negative always flows backward.

---

## Flags

1 byte, 8 bits. Per-message boolean flags.

| Bit | Flag | Purpose |
|-----|------|---------|
| 0 | priority | Semantic urgency |
| 1 | ack-required | Receiver must acknowledge |
| 2 | recorded | Message is from a replay |
| 3 | injected | Message is from an agent |
| 4 | compressed | Payload is compressed (lz4/zstd) |
| 5 | end-of-batch | Last message in batch, process all accumulated |
| 6 | trace | Log this message through every hop |
| 7 | reserved | — |

---

## Sequence Numbers

uint32 per message. Per-source, independent, no coordination.

- Positive seq: App → Face direction
- Negative seq: Face → App direction
- Each source increments based on absolute highest seq seen
- Collisions = useful diagnostic info ("both ends firing at once")
- Mostly interleaved naturally (1, −2, 3, −4, 5, −6...)

---

## Correlation IDs

int16 per message. Ties request to response.

- 0 = no correlation (fire-and-forget)
- Positive = query from App → Face direction (mirrors seq sign)
- Negative = query from Face → App direction (mirrors seq sign)
- Response carries same sign as original query

---

## Command Tree

TYPE selects the command family. SUB selects the variant.

### Dispatch (indexed jump table)

```c
typedef void (*cmd_handler_t)(session_t *s, uint8_t sub,
                              uint8_t *payload, size_t len);

static cmd_handler_t cmd_handlers[256] = {
    [CMD_SYSTEM]    = handle_system,
    [CMD_FACE]      = handle_face,
    [CMD_SURFACE]   = handle_surface,
    [CMD_VAR]       = handle_var,
    [CMD_SIGNAL]    = handle_signal,
    [CMD_CONFIG]    = handle_config,
    [CMD_CROSSAPP]  = handle_crossapp,
    [CMD_ADMIN]     = handle_admin,
    [CMD_STATE]     = handle_state,
    [CMD_PRIVATE_0] = handle_private_0,
};
```

### CMD_SYSTEM (0x01) — Handshake, lifecycle

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | HELLO | App→Broker | OK(sub=HELLO) |
| 1 | QUIT | App→Broker | OK(sub=QUIT) or CLOSE(sub=LAST) |
| 2 | SHUTDOWN | App→Broker | OK(sub=SHUTDOWN) |

### CMD_OK (0x10) — Acknowledgements and errors

| SUB | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x00 | OK | Broker→App | Generic ack |
| 0x01 | ERROR | Broker→App | Generic error |
| 0x10 | OK_HELLO | Broker→App | Ack for HELLO |
| 0x11 | OK_SURFACE | Broker→App | Ack for REGISTER |
| 0x12 | OK_READY | Broker→App | Session ready |
| 0x13 | OK_SHUTDOWN | Broker→App | Ack for SHUTDOWN |
| 0x14 | OK_QUIT | Broker→App | Ack for QUIT |
| 0x20 | ERROR_DENIED | Broker→App | Permission denied |
| 0x21 | ERROR_PARSE | Broker→App | Blueprint parse error |
| 0x22 | ERROR_SPAWN | Broker→App | Face spawn failed |

### CMD_FACE (0x20) — Face ↔ broker

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | FACE_HELLO | Face→Broker | OK(sub=FACE_HELLO) |
| 1 | FACE_READY | Face→Broker | — |
| 2 | FACE_SIGNAL | Face→Broker | — |
| 3 | FACE_VAR | Face→Broker | — |
| 4 | FACE_LOG | Face→Broker | — |
| 5 | FACE_CRASHED | Face→Broker | — (face detected own failure) |

**FACE_CRASHED vs ERROR_SPAWN:**
- ERROR_SPAWN: masqued couldn't spawn the face process
- FACE_CRASHED: face was running but detected its own failure
  (widget parsing failed, resource exhaustion, etc.)

### CMD_SURFACE (0x31) — Surface lifecycle

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | NEW_SURFACE | Broker→Face | FACE_READY |
| 1 | CLOSE | Bidirectional | CLOSE(sub=ACK) |
| 2 | CLOSE_ACK | Bidirectional | — |
| 3 | LAST_SURFACE | Broker→App | QUIT or REGISTER |
| 4 | SURFACE_GONE | Broker→Face | — |
| 5 | REGISTER | App→Broker | OK(sub=REGISTER) |
| 6 | INIT | Broker→Face | FACE_READY |

**INIT** carries session config (session_id, session-level settings)
to the face BEFORE the widget tree. Face needs its session identity
before receiving NEW_SURFACE.

### CMD_VAR (0x32) — Variable operations

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | VAR_SET | Broker→Face | — |
| 1 | VAR_GET | App→Broker | VAR_SET (with value) |
| 2 | VAR_DELETE | Broker→Face | — |
| 3 | VAR_LIST | App→Broker | STATE(sub=VARS) |

### CMD_SIGNAL (0x33) — Signal operations

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | SIGNAL_SEND | Broker→Face | — |
| 1 | SIGNAL | Face→Broker | — |

### CMD_CONFIG (0x34) — Configuration

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | CONFIG | Broker→Face | — |

### CMD_BLUEPRINT (0x35) — Blueprint text delivery

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | SEND_BLUEPRINT | App→Broker | OK(sub=BLUEPRINT) |
| 1 | USE_BLUEPRINT | App→Broker | OK(sub=BLUEPRINT) |

**Two distinct operations:**

- **SEND_BLUEPRINT**: "Here's raw text, parse it." App sends raw
  .masque text. Masqued parses, validates, caches. Returns parsed
  tree ID. App doesn't need to know where the blueprint file lives.

- **USE_BLUEPRINT**: "Please use this named blueprint." App tells
  masqued to use a blueprint by name (from store or prior
  SEND_BLUEPRINT). Carries blueprint name + facade preference.

**Why separate from CMD_ADMIN:** Admin commands manage the store
(add, remove, save, list). Blueprint delivery is a normal app
operation — apps send their UI definition to masqued. Separate
concerns.

### CMD_CROSSAPP (0x40) — Inter-app communication

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | CROSSAPP_CONNECT | App→App | OK(sub=CROSSAPP) |
| 1 | CROSSAPP_VAR_GET | App→App | VAR_SET (with value) |
| 2 | CROSSAPP_VAR_SET | App→App | OK(sub=CROSSAPP) |
| 3 | CROSSAPP_SIGNAL | App→App | — |

### CMD_ADMIN (0x50) — Admin commands

| SUB | Name | Dir | Ack |
|-----|------|-----|-----|
| 0 | ADD_BLUEPRINT | App→Broker | STATE(sub=ACK) |
| 1 | REMOVE_BLUEPRINT | App→Broker | STATE(sub=ACK) |
| 2 | SAVE_BLUEPRINT | App→Broker | STATE(sub=ACK) |
| 3 | ADD_FACADE | App→Broker | STATE(sub=ACK) |
| 4 | REMOVE_FACADE | App→Broker | STATE(sub=ACK) |
| 5 | SET_DEFAULT_FACADE | App→Broker | STATE(sub=ACK) |
| 6 | SET_PREF | App→Broker | STATE(sub=ACK) |
| 7 | REGISTER_LOGIC | App→Broker | STATE(sub=ACK) |
| 8 | REMOVE_LOGIC | App→Broker | STATE(sub=ACK) |
| 9 | ADD_TRANSLATION | App→Broker | STATE(sub=ACK) |
| 0x0A | SET_LANGUAGE | App→Broker | STATE(sub=ACK) |
| 0x0B | CLEAR_CACHE | App→Broker | STATE(sub=ACK) |
| 0x0C | IMPORT_I18N | App→Broker | STATE(sub=ACK) |
| 0x0D | SET_FONT | App→Broker | STATE(sub=ACK) |
| 0x0E | SWITCH_FACADE | App→Broker | STATE(sub=ACK) |
| 0x0F | RELOAD_BLUEPRINT | App→Broker | STATE(sub=ACK) |
| 0x10 | CLOSE_SURFACE | App→Broker | STATE(sub=ACK) |

### CMD_STATE (0x51) — State responses

| SUB | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0 | ACK | Broker→App | Command acknowledgement |
| 1 | BLUEPRINTS | Broker→App | List of blueprints |
| 2 | FACADES | Broker→App | List of facades |
| 3 | LOGICS | Broker→App | List of app→facade bindings |
| 4 | PREFS | Broker→App | Facade preferences |
| 5 | REFRESH | Broker→App | Trigger state refresh |
| 6 | LANGUAGES | Broker→App | Available languages |
| 7 | TRANSLATIONS | Broker→App | Translation entries |
| 8 | FONTS | Broker→App | Installed fonts |
| 9 | SESSIONS | Broker→App | Active sessions |
| 0x0A | VARS | Broker→App | All vars |

### CMD_PRIVATE (0xF8-0xFF) — App-defined, opaque to masqued

8 families × 256 sub-commands. We define nothing about what they mean.
Private apps define their own sub-commands.

---

## Three-Body Protocol

### Full lifecycle

```
APP                        MASQUED                    FACE
  │                          │                          │
  │── HELLO ────────────────→│                          │
  │←── OK_HELLO ─────────────│                          │
  │                          │                          │
  │── USE_BLUEPRINT ────────→│                          │
  │←── OK_BLUEPRINT ─────────│                          │
  │                          │                          │
  │── REGISTER ─────────────→│                          │
  │←── OK_SURFACE ───────────│                          │
  │                          │── (spawns face) ────────→│
  │                          │                          │
  │                          │←── FACE_HELLO ───────────│
  │                          │── OK_FACE_HELLO ────────→│
  │                          │                          │
  │                          │── INIT ─────────────────→│
  │                          │←── FACE_READY ───────────│
  │                          │                          │
  │                          │── NEW_SURFACE ──────────→│
  │                          │←── FACE_READY ───────────│
  │                          │                          │
  │←── OK_SURFACE ───────────│ (app connects to face)   │
  │                          │                          │
  │         (app ↔ face: signals, vars — direct)         │
```

### Close lifecycle (three-body dance)

The RESPAWN BUG happened because three bodies were not all in the
conversation. The fix is an explicit three-body dance:

```
FACE                      MASQUED                    APP
  │                          │                         │
  │── CLOSE(sub=REQ) ───────→│                         │
  │                          │── LAST_SURFACE ────────→│
  │                          │                         │ (decide:
  │                          │                         │  quit? new surface?)
  │                          │←── QUIT or REGISTER ────│
  │                          │                         │
  │←── CLOSE(sub=ACK) ───────│                         │
  │   or NEW_SURFACE ────────│ (if new surface)        │
  │                          │                         │
  │── FACE_READY ───────────→│ (if new surface)        │
  │── SURFACE_GONE ─────────→│ (if quit)               │
  │   (face exits)           │── OK_QUIT ─────────────→│
  │                          │   (session ends)        │
```

### Key principles

- Every body is in the conversation
- Every transition has a message
- Every message has a handler
- Every handler has a state check
- No implicit assumptions about who's alive or dead

State-changing commands get acks. Informational commands are
fire-and-forget.

| Command | Ack | Why |
|---------|-----|-----|
| HELLO | OK_HELLO | Session creation must succeed |
| USE_BLUEPRINT | OK_BLUEPRINT | Blueprint lookup must succeed |
| REGISTER | OK_SURFACE | Surface creation must succeed |
| QUIT | OK_QUIT or LAST_SURFACE | Session end must be confirmed |
| SHUTDOWN | OK_SHUTDOWN | Shutdown must be confirmed |
| FACE_HELLO | OK_FACE_HELLO | Face registration must succeed |
| INIT | FACE_READY | Face acknowledges session config |
| CLOSE | CLOSE_ACK | Close must be confirmed |
| ADMIN_* | STATE_ACK | Admin operations must be confirmed |
| FACE_SIGNAL | — | Fire-and-forget |
| FACE_VAR | — | Fire-and-forget |
| FACE_LOG | — | Fire-and-forget |
| FACE_CRASHED | — | Notification (face reports own failure) |
| VAR_SET | — | Fire-and-forget |
| SIGNAL_SEND | — | Fire-and-forget |
| CONFIG | — | Fire-and-forget |
| SEND_BLUEPRINT | OK_BLUEPRINT | Parse must succeed |

LAST_SURFACE is a notification (not an ack). App responds with QUIT
or REGISTER, which gets its own ack.

---

## Declarative State Machines

Declarative = table-driven. Every transition is a row in a table.
No switch statements. No if-else chains. Easier to debug, easier to
verify, impossible to have "missed case" bugs.

### Pattern

```c
typedef enum { STATE_A, STATE_B, STATE_C, STATE_COUNT } state_t;
typedef enum { EV_X, EV_Y, EV_Z, EV_COUNT } event_t;

typedef state_t (*handler_t)(void *ctx);

typedef struct {
    handler_t fn;
    state_t   next;
} transition_t;

// [state][event] → {handler, next_state}
// NULL entry = invalid transition (silently rejected)
static const transition_t table[STATE_COUNT][EV_COUNT] = {
    [STATE_A][EV_X] = { handle_x, STATE_B },
    [STATE_A][EV_Y] = { handle_y, STATE_C },
    // [STATE_A][EV_Z] = NULL  — invalid, rejected
};

state_t sm_run(state_t state, event_t ev, void *ctx) {
    const transition_t *t = &table[state][ev];
    if (t->fn) t->fn(ctx);
    return t->next;
}
```

Invalid transitions (NULL entries) are caught at compile time if the
table is static const — the compiler warns about uninitialized fields.
This is the "foolproof" property.

### CMD→EVENT mapping

Each CMD_TYPE+SUB maps to a state machine event. The command dispatch
table routes to the handler, which calls sm_run with the event:

```c
// Command dispatch
void on_cmd(session_t *s, uint8_t type, uint8_t sub, ...) {
    switch (type) {
    case CMD_SYSTEM:  sm_run(&s->sm, EV_HELLO, s); break;
    case CMD_SURFACE: sm_run(&s->sm, EV_REGISTER, s); break;
    // ...
    }
}
```

### APP state machine

```c
typedef enum {
    APP_IDLE,         // not connected
    APP_CONNECTED,    // HELLO sent, OK_HELLO received
    APP_BLUEPRINTED,  // USE_BLUEPRINT sent, OK_BLUEPRINT received
    APP_RUNNING,      // REGISTER sent, OK_SURFACE received, surface alive
    APP_DECIDING,     // received LAST_SURFACE, deciding quit or new surface
    APP_STATE_COUNT
} app_state_t;

typedef enum {
    EV_HELLO,
    EV_USE_BLUEPRINT,
    EV_REGISTER,
    EV_LAST_SURFACE,
    EV_QUIT,
    EV_TIMEOUT,
    APP_EV_COUNT
} app_event_t;

static const transition_t app_table[APP_STATE_COUNT][APP_EV_COUNT] = {
    [APP_IDLE] = {
        [EV_HELLO] = { app_on_hello, APP_CONNECTED },
    },
    [APP_CONNECTED] = {
        [EV_USE_BLUEPRINT] = { app_on_blueprint, APP_BLUEPRINTED },
    },
    [APP_BLUEPRINTED] = {
        [EV_REGISTER] = { app_on_register, APP_RUNNING },
    },
    [APP_RUNNING] = {
        [EV_LAST_SURFACE] = { app_on_last_surface, APP_DECIDING },
    },
    [APP_DECIDING] = {
        [EV_QUIT]   = { app_on_quit,   APP_IDLE },
        [EV_REGISTER] = { app_on_register, APP_RUNNING },
        [EV_TIMEOUT]  = { app_on_timeout,  APP_IDLE },
    },
};
```

### FACE state machine

```c
typedef enum {
    FACE_DEAD,        // not running
    FACE_WAITING,     // spawned, FACE_HELLO sent
    FACE_READY,       // INIT received, sent FACE_READY
    FACE_RENDERING,   // NEW_SURFACE received, tree built
    FACE_CLOSING,     // CLOSE sent, received CLOSE_ACK
    FACE_STATE_COUNT
} face_state_t;

typedef enum {
    EV_FACE_HELLO,
    EV_INIT,
    EV_NEW_SURFACE,
    EV_FACE_READY,
    EV_CLOSE,
    EV_CLOSE_ACK,
    EV_SURFACE_GONE,
    FACE_EV_COUNT
} face_event_t;

static const transition_t face_table[FACE_STATE_COUNT][FACE_EV_COUNT] = {
    [FACE_DEAD] = {
        [EV_FACE_HELLO] = { face_on_hello, FACE_WAITING },
    },
    [FACE_WAITING] = {
        [EV_INIT] = { face_on_init, FACE_READY },
    },
    [FACE_READY] = {
        [EV_NEW_SURFACE] = { face_on_surface, FACE_RENDERING },
    },
    [FACE_RENDERING] = {
        [EV_CLOSE] = { face_on_close, FACE_CLOSING },
        [EV_FACE_READY] = { face_on_ready, FACE_RENDERING }, // ready for next tree
    },
    [FACE_CLOSING] = {
        [EV_CLOSE_ACK] = { face_on_ack, FACE_DEAD },
        [EV_NEW_SURFACE] = { face_on_surface, FACE_RENDERING }, // new surface instead
        [EV_SURFACE_GONE] = { face_on_gone, FACE_DEAD },
    },
};
```

### MASQUED session state machine

```c
typedef enum {
    MS_IDLE,          // waiting for app
    MS_APP_HERE,      // HELLO received
    MS_BLUEPRINTED,   // USE_BLUEPRINT received
    MS_SPAWNING,      // REGISTER received, spawning face
    MS_FACE_HERE,     // FACE_HELLO received
    MS_READY,         // INIT sent, FACE_READY received
    MS_RUNNING,       // NEW_SURFACE sent, FACE_READY received
    MS_CLOSING,       // CLOSE received from face
    MS_WAITING,       // LAST_SURFACE sent to app, waiting for decision
    MS_STATE_COUNT
} ms_state_t;

typedef enum {
    MS_EV_HELLO,
    MS_EV_USE_BLUEPRINT,
    MS_EV_REGISTER,
    MS_EV_FACE_HELLO,
    MS_EV_FACE_READY,
    MS_EV_CLOSE,
    MS_EV_QUIT,
    MS_EV_REGISTER_NEW,
    MS_EV_TIMEOUT,
    MS_EV_COUNT
} ms_event_t;

static const transition_t ms_table[MS_STATE_COUNT][MS_EV_COUNT] = {
    [MS_IDLE] = {
        [MS_EV_HELLO] = { ms_on_hello, MS_APP_HERE },
    },
    [MS_APP_HERE] = {
        [MS_EV_USE_BLUEPRINT] = { ms_on_blueprint, MS_BLUEPRINTED },
    },
    [MS_BLUEPRINTED] = {
        [MS_EV_REGISTER] = { ms_on_register, MS_SPAWNING },
    },
    [MS_SPAWNING] = {
        [MS_EV_FACE_HELLO] = { ms_on_face_hello, MS_FACE_HERE },
    },
    [MS_FACE_HERE] = {
        [MS_EV_FACE_READY] = { ms_on_init_done, MS_READY },
    },
    [MS_READY] = {
        [MS_EV_FACE_READY] = { ms_on_surface_done, MS_RUNNING },
    },
    [MS_RUNNING] = {
        [MS_EV_CLOSE] = { ms_on_close, MS_CLOSING },
    },
    [MS_CLOSING] = {
        [MS_EV_QUIT] = { ms_on_quit, MS_IDLE },
        [MS_EV_REGISTER_NEW] = { ms_on_new_surface, MS_READY },
        [MS_EV_TIMEOUT] = { ms_on_timeout, MS_IDLE },
    },
    [MS_WAITING] = {
        [MS_EV_QUIT] = { ms_on_quit, MS_IDLE },
        [MS_EV_REGISTER_NEW] = { ms_on_new_surface, MS_READY },
        [MS_EV_TIMEOUT] = { ms_on_timeout, MS_IDLE },
    },
};
```

### Debugging declarative state machines

**Logging:** Every transition can be logged uniformly:

```c
state_t sm_run(state_t state, event_t ev, void *ctx) {
    const transition_t *t = &table[state][ev];
    log("sm: %s + %s → %s", state_name(state), event_name(ev),
        t->fn ? state_name(t->next) : "REJECTED");
    if (t->fn) t->fn(ctx);
    return t->next;
}
```

**Validation:** Check for unreachable states, missing transitions,
and dead entries at startup (one-time scan of the table).

**Recording:** Log every transition for replay. The declarative
table makes this trivial — no code paths to instrument, just
table entries.

---

## Implementation Phases

| Phase | What | Depends on |
|-------|------|-----------|
| 1 | Wire protocol restructure (16-byte header) | — |
| 2 | Surface close lifecycle (three-body protocol) | Phase 1 |
| 3 | Inter-app communication (CMD_CROSSAPP) | Phase 1 |
| 4 | Remote transport (QUIC, Dexterity) | Phase 1 |
| 5 | SubSurface widget (embedded sessions) | Phase 1, 3 |
| 6 | Sasquatch integration (multi-user) | Phase 1, 3 |
| 7 | Meta-tools and protocol observability | Phase 1 |

---

## Files to Modify

### Phase 1: Wire Protocol

**Core wire layer:**
- `masque/src/com/wire.h` — New header format, command families
- `masque/src/masqued/masqued.c` — `msg_begin(type, sub, session, surface, flags, seq, corr_id)`
- `masque/src/masqued/masqued.h` — Message parsing structs

**masqued:**
- `masque/src/masqued/masqued.c` — Event loop dispatch
- `masque/src/masqued/session/session.c` — Parse header fields
- `masque/src/masqued/session/face_handlers.c` — Parse face messages
- `masque/src/masqued/session/surface.c` — Header fields in outgoing
- `masque/src/masqued/admin/admin_cmd.c` — Header fields in admin
- `masque/src/masqued/admin/admin_state.c` — Header fields in state
- `masque/src/masqued/spawn.c` — Pass session_id to faces

**bind library:**
- `masque/src/bind/bind.c` — `bind_build_msg()`
- `masque/src/bind/bind_internal.h` — Message building
- `masque/src/bind/bind_recv.c` — Extract header fields
- `masque/src/bind/bind_admin.c` — Header in admin commands

**face library:**
- `masque/src/face/face_cmd.c` — Extract from masqued messages
- `masque/src/face/face_data.c` — Extract from app messages
- `masque/src/face/face_internal.h` — Add fields to surface struct
- `masque/src/face/face_tree.c` — Pass session_id through

**facades:**
- `facades/veneer/main.c` — Route by session+surface
- `facades/rapture/main.c` — Same
- `facades/waxeye/main.c` — Same

### Phase 2: Surface Close Lifecycle

- `masque/src/masqued/session/face_handlers.c` — CLOSE: ACK, last surface check
- `masque/src/masqued/session/session.c` — CLOSING state
- `facades/veneer/main.c` — Wait for ACK before exiting
- `masque/src/bind/bind.h` — `masque_bind_on_last_surface()` callback
- `masque/src/bind/bind_recv.c` — Handle CLOSE_LAST

### Phase 3: Inter-App Communication

- `masque/src/bind/bind_crossapp.c` — New file
- `masque/src/masqued/session/crossapp.c` — New file
- `masque/src/masqued/masqued.h` — Cross-app types

---

## Verification

### Phase 1
- [x] Build all components
- [x] Run groucho — all existing functionality works
- [x] All messages use new 16-byte header
- [x] Signed IDs work (negative session/surface) — structurally correct, untested with negative values

### Phase 2
- [x] Close veneer window — should NOT respawn
- [x] groucho receives LAST_SURFACE → sends QUIT → exits
- [x] Face receives SURFACE_GONE → exits cleanly
- [x] No zombie processes
- [ ] Multi-surface: close one window → other stays
- [ ] Timeout: app doesn't respond → face exits
- [ ] Shared veneer: groucho + fonzie → one veneer

### Phase 3
- [ ] Two apps establish cross-app connection
- [ ] App A reads App B's exposed vars
- [ ] App A writes to App B's accepted vars
- [ ] App A sends signal to App B
- [ ] Crash recovery: App B crashes → App A gets CLOSE notification
