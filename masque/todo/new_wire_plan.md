# Wire Protocol Restructure

## Problem

When the user closes the veneer window, masqued respawns it.
The face exits before masqued processes the close message.

## Current Architecture

### Two channels per face
```
Command channel: face ↔ masqued (FACE socket)
Data channel:    face ↔ app    (direct, after handoff)
```

### Wire format
```
[type:u8] [surface_id:u16] [payload...]
```
3 bytes header. Session_id is NOT on the wire — it's internal state.

### Connection model
- Per-surface: each surface gets its own IPC socket
- Face listens, masqued connects to face's listen socket
- After handoff, app connects DIRECTLY to face's listen socket
- Routing is implicit — one connection = one surface

### Why the current model breaks with shared faces

If one veneer handles multiple apps:
- App A (session=1) connects to veneer's listen socket
- App B (session=2) connects to veneer's listen socket
- veneer receives signals — but which session? Which surface?
- No way to tell without session_id + surface_id on the wire

---

## New Wire Format

```
[type:u8][session:u32][surface:u16][sub:u8][flags:u8][seq:u32][corr_id:u32]
```

**16 bytes.** Every field is there for a reason.

| Field | Size | Purpose |
|-------|------|---------|
| type | 1 byte | Command family (256) |
| session | 4 bytes | Session routing (+ positive = literal, − negative = named binding) |
| surface | 2 bytes | Surface routing (+ positive = literal, − negative = named binding) |
| sub | 1 byte | Sub-command (256 per family) |
| flags | 1 byte | Per-message boolean flags (8 bits) |
| seq | 4 bytes | Sequence number (+ app→face, − face→app) |
| corr_id | 2 bytes | Correlation ID (+ app→face, − face→app, 0 = unused) |

### Design Principles

**Explicit routing, implicit connection.** The wire header carries full
routing context (session + surface). Connections are just transport —
they don't define identity or routing.

**Jump table dispatch.** Two-level dispatch: type → handler, sub →
sub-handler. O(1), 2KB tables, L1 cache. No if-else chains.

**Signed integers for routing.** Positive = literal ID (known at send
time). Negative = named binding (resolved by broker). Same pattern as
TAG_BIND_* in value types.

**Sequence numbers are cheap tracing.** Per-source, independent, no
coordination. Collisions happen when both ends fire simultaneously —
that's useful diagnostic info. Much cheaper than timestamps (no kernel
syscall, no clock_gettime).

**Correlation IDs for request/response.** 0 = fire-and-forget. Non-zero
= ties a query to its response. Enables agent queries, conditional
logic, debugging.

---

## Command Families

### Command family constants (type byte)

```c
/* System commands */
#define CMD_HELLO       0x01  /* app → broker: identify, get session */
#define CMD_REGISTER    0x02  /* app → broker: register blueprint */
#define CMD_QUIT        0x04  /* app → broker: close session */
#define CMD_SHUTDOWN    0x05  /* app → broker: shut down masqued */

/* Broker → app responses */
#define CMD_OK          0x10  /* session ready, surface created, etc */
#define CMD_ERROR       0x12  /* error message */

/* Face commands */
#define CMD_FACE_HELLO  0x20  /* face → broker: identify session */
#define CMD_FACE_READY  0x21  /* face → broker: tree rendered */
#define CMD_FACE_SIGNAL 0x22  /* face → broker: user interaction */
#define CMD_FACE_VAR    0x23  /* face → broker: widget state update */
#define CMD_FACE_LOG    0x24  /* face → broker: log message */

/* Broker → face commands */
#define CMD_INIT        0x30  /* broker → face: initialize */
#define CMD_NEW_SURFACE 0x31  /* broker → face: widget tree */
#define CMD_CLOSE       0x32  /* bidirectional: close lifecycle */
#define CMD_VAR_SET     0x34  /* broker → face: update var */
#define CMD_SIGNAL_SEND 0x35  /* broker → face: inject signal */
#define CMD_CONFIG      0x36  /* broker → face: stylesheet/config */
#define CMD_RECONNECT   0x40  /* broker → app: facade swapped */

/* Cross-app commands */
#define CMD_CROSSAPP    0x40  /* inter-app communication */

/* Admin commands */
#define CMD_ADMIN       0x50  /* admin commands (blueprints, facades) */
#define CMD_STATE       0x60  /* state responses (lists, acks) */

/* 8 private command families (248-255) — app-specific, opaque to masqued.
   We define nothing about what they mean or how they're used.
   Private apps define their own sub-commands. */
#define CMD_PRIVATE_0   0xF8
#define CMD_PRIVATE_1   0xF9
#define CMD_PRIVATE_2   0xFA
#define CMD_PRIVATE_3   0xFB
#define CMD_PRIVATE_4   0xFC
#define CMD_PRIVATE_5   0xFD
#define CMD_PRIVATE_6   0xFE
#define CMD_PRIVATE_7   0xFF
```

### Sub-command constants (sub byte)

Each command family defines its own sub-commands:

```c
/* --- CMD_CLOSE sub-commands --- */
#define CLOSE_REQUEST   0  /* close this surface */
#define CLOSE_ACK       1  /* close confirmed */
#define CLOSE_LAST      2  /* last surface in session */
#define CLOSE_GONE      3  /* all surfaces gone, exit */

/* --- CMD_CROSSAPP sub-commands --- */
#define CROSSAPP_CONNECT    0  /* initial handshake */
#define CROSSAPP_VAR_GET    1  /* read var from other app */
#define CROSSAPP_VAR_SET    2  /* write var to other app */
#define CROSSAPP_SIGNAL     3  /* send signal to other app */

/* --- CMD_ADMIN sub-commands --- */
#define ADMIN_ADD_BLUEPRINT     0
#define ADMIN_REMOVE_BLUEPRINT  1
#define ADMIN_SAVE_BLUEPRINT    2
#define ADMIN_ADD_FACADE        3
#define ADMIN_REMOVE_FACADE     4
#define ADMIN_SET_DEFAULT_FACADE 5
#define ADMIN_SET_PREF          6
#define ADMIN_REGISTER_LOGIC    7
#define ADMIN_REMOVE_LOGIC     8
#define ADMIN_ADD_TRANSLATION   9
#define ADMIN_SET_LANGUAGE     10
#define ADMIN_CLEAR_CACHE      11
#define ADMIN_IMPORT_I18N      12
#define ADMIN_SET_FONT         13
#define ADMIN_SWITCH_FACADE    14
#define ADMIN_RELOAD_BLUEPRINT 15
#define ADMIN_CLOSE_SURFACE    16

/* --- CMD_STATE sub-commands --- */
#define STATE_BLUEPRINTS    0
#define STATE_FACADES       1
#define STATE_LOGICS        2
#define STATE_PREFS         3
#define STATE_ACK           4
#define STATE_REFRESH       5
#define STATE_LANGUAGES     6
#define STATE_TRANSLATIONS  7
#define STATE_FONTS         8
#define STATE_SESSIONS      9
```

### Jump table dispatch

```c
typedef void (*cmd_handler_t)(session_t *s, uint8_t sub,
                              uint8_t *payload, size_t len);

static cmd_handler_t cmd_handlers[256] = {
    [CMD_HELLO]      = handle_hello,
    [CMD_REGISTER]   = handle_register,
    [CMD_QUIT]       = handle_quit,
    [CMD_CLOSE]      = handle_close,
    [CMD_CROSSAPP]   = handle_crossapp,
    [CMD_ADMIN]      = handle_admin,
    /* NULL for unused slots */
};

void dispatch(session_t *s, uint8_t type, uint8_t sub,
              uint8_t *payload, size_t len) {
    cmd_handler_t handler = cmd_handlers[type];
    if (handler) handler(s, sub, payload, len);
}
```

---

## Flags

1 byte, 8 bits. Per-message boolean flags.

| Bit | Flag | Purpose |
|-----|------|---------|
| 0 | priority | Semantic urgency (not transport priority) |
| 1 | ack-required | Receiver must acknowledge |
| 2 | recorded | Message is from a replay |
| 3 | injected | Message is from an agent, not a user |
| 4 | compressed | Payload is compressed (lz4/zstd) |
| 5 | end-of-batch | Last message in a batch, receiver processes all accumulated |
| 6 | trace | Log this message through every hop (live debugging) |
| 7 | reserved | — |

---

## Sequence Numbers

uint32 per message. Per-source, independent, no coordination.

- Positive seq: App → Face direction (outbound from app)
- Negative seq: Face → App direction (outbound from face)
- Each source increments based on the absolute highest seq it has seen
- No shared state, no central sequencer — zero latency cost
- Collisions are fine — they won't break anything
- Collisions tell you "events got hectic, both ends firing at the same time" — useful diagnostic info
- Much cheaper than timestamps (4 bytes vs 8+, no kernel call)
- Mostly interleaved naturally (1, -2, 3, -4, 5, -6...)
- The alternative (central sequencer) would kill latency

---

## Correlation IDs

int16 per message. Ties a request to its response.

- 0 = no correlation (fire-and-forget)
- Positive = query came from App → Face direction (mirrors seq sign)
- Negative = query came from Face → App direction (mirrors seq sign)
- Response carries the same sign as the original query
- Enables: agent queries, conditional logic, debugging, shared sessions
- int16 range: 32,767 queries per direction — more than enough
- Cost: 2 bytes per message (0 when unused)

---

## Signed Session/Surface IDs

Session and surface IDs use signed integers:

```
session_id:
  > 0: live, routable session (can be forwarded to sasquatch, Dexterity)
  = 0: session-level message (no specific session)
  < 0: local-only, not routable (never leaves this masqued)

surface_id:
  > 0: forward — toward receiver (windows, rendered surfaces)
  = 0: session-level message (no specific surface)
  < 0: backward — toward sender (contexts, processes, workers)
```

**Session ID — Positive/Negative:**

Positive = live, routable session. Can be forwarded to sasquatch,
Dexterity, remote masqueds. Visible to other components. Persistent.

Negative = local-only, not routable. Never forwarded upstream. Scoped
to this masqued instance. Ephemeral by nature.

Tentative negative values (not final):

| Range | Meaning |
|-------|---------|
| 0 | Loopback/self |
| -1 | Broadcast (all local sessions) |
| -2 | Bootstrap (before session assignment) |
| -10 to -99 | Private/replay sessions (from disc, for debugging) |
| -100 to -199 | Agent sessions (synthetic, not human-initiated) |
| -200 | Blackhole (drop this message) |

**Surface ID — Positive/Negative:**

Positive = forward direction — toward receiver. A window on a face.
The traditional surface: a rendered widget tree.

Negative = backward direction — toward sender. A context, process,
or worker within the app. NOT a rendered window. A logical endpoint.

App-defined semantics (like facades — we route, they define):
- Multi-threaded app: -1 = thread1, -2 = thread2, -3 = thread3
- sasquatch worker: -45 = process #45 in the chain
- Service app: -1 = file picker endpoint, -2 = clipboard endpoint
- Inter-app: negative surface = specific worker slice to address

**Global agreed flow (fixed direction):**

Upstream/downstream is agreed at connection time and fixed for the
session. Positive always flows one way (toward downstream/receiver).
Negative always flows the other way (toward upstream/sender).

In a chain: A → B → C
- Positive surfaces flow forward (A→B→C)
- Negative surfaces flow backward (C→B→A)

Each peer interprets positive/negative relative to the agreed flow
direction, not relative to who's sending. The direction is stable
across the entire chain.

---

## Surface Close Lifecycle

### New wire commands (sub-commands of CMD_CLOSE)

| Sub-command | Name | Direction | Purpose |
|-------------|------|-----------|---------|
| CLOSE_REQUEST (0) | Close Request | face→broker | Face wants to close |
| CLOSE_ACK (1) | Close ACK | broker→face | Close confirmed, safe to exit |
| CLOSE_LAST (2) | Last Surface | broker→app | Last surface in session |
| CLOSE_GONE (3) | Surface Gone | broker→face | All surfaces gone, exit |

### State Machine

```
Surface states:
  INIT → WAITING_FACE → WAITING_READY → RUNNING → CLOSING → DEAD

CLOSING (new):
  - Face sent CLOSE_SURFACE, ACK received
  - masqued sent CLOSE_LAST to app (if last surface)
  - Waiting for app decision (quit or new surface)
  - Timeout → DEAD → face can exit
```

---

## Implementation Phases

| Phase | What | Depends on |
|-------|------|-----------|
| 1 | Wire protocol restructure (16-byte header) | — |
| 2 | Surface close lifecycle (CLOSING state) | Phase 1 |
| 3 | Inter-app communication (CMD_CROSSAPP) | Phase 1 |
| 4 | Remote transport (QUIC, Dexterity) | Phase 1 |
| 5 | SubSurface widget (embedded sessions) | Phase 1, 3 |
| 6 | Sasquatch integration (multi-user) | Phase 1, 3 |
| 7 | Meta-tools and protocol observability | Phase 1 |

Each phase builds on Phase 1. Phase 1 is the foundation.

---

## Files to Modify

### Phase 1: Wire Protocol

#### Core wire layer
| File | Change |
|------|--------|
| `masque/src/com/wire.h` | New header format, command families, sub-commands |
| `masque/src/masqued/masqued.c` | `msg_begin(type, sub, session, surface, flags, seq, corr_id)` |
| `masque/src/masqued/masqued.h` | Message parsing structs: all header fields |

#### masqued (broker)
| File | Change |
|------|--------|
| `masque/src/masqued/masqued.c` | Event loop dispatch: extract all header fields |
| `masque/src/masqued/session/session.c` | Parse session/surface/sub from incoming messages |
| `masque/src/masqued/session/face_handlers.c` | Parse session/surface/sub from face messages |
| `masque/src/masqued/session/surface.c` | Include all header fields in outgoing messages |
| `masque/src/masqued/admin/admin_cmd.c` | Include all header fields in admin responses |
| `masque/src/masqued/admin/admin_state.c` | Include all header fields in state responses |
| `masque/src/masqued/spawn.c` | Pass session_id to spawned faces |

#### bind library (app-facing)
| File | Change |
|------|--------|
| `masque/src/bind/bind.c` | `bind_build_msg(type, sub, session, surface, flags, seq, corr_id)` |
| `masque/src/bind/bind_internal.h` | Message building: all header fields |
| `masque/src/bind/bind_recv.c` | Extract all header fields, route by session+surface |
| `masque/src/bind/bind_admin.c` | Include all header fields in admin commands |

#### face library (facade-facing)
| File | Change |
|------|--------|
| `masque/src/face/face_cmd.c` | Extract all header fields from masqued messages |
| `masque/src/face/face_data.c` | Extract all header fields from app messages |
| `masque/src/face/face_internal.h` | Add session_id, seq, corr_id to surface struct |
| `masque/src/face/face_tree.c` | Pass session_id through tree parsing |

#### facades
| File | Change |
|------|--------|
| `facades/veneer/main.c` | Route callbacks by session_id + surface_id |
| `facades/rapture/main.c` | Same |
| `facades/waxeye/main.c` | Same |

### Phase 2: Surface Close Lifecycle

| File | Change |
|------|--------|
| `masque/src/masqued/session/face_handlers.c` | CLOSE: send ACK, check if last surface |
| `masque/src/masqued/session/session.c` | CLOSE: CLOSING state, don't kill face immediately |
| `masque/src/masqued/session/face_handlers.c` | DISCONNECT: if CLOSING/DEAD, don't respawn |
| `facades/veneer/main.c` | Wait for ACK + instructions before exiting |
| `masque/src/bind/bind.h` | `masque_bind_on_last_surface()` callback |
| `masque/src/bind/bind_recv.c` | Handle CLOSE_LAST from broker |

### Phase 3: Inter-App Communication

| File | Change |
|------|--------|
| `masque/src/bind/bind_crossapp.c` | New file: cross-app logic |
| `masque/src/masqued/session/crossapp.c` | New file: cross-app registry |
| `masque/src/masqued/masqued.h` | Add cross-app types |

---

## Verification

### Phase 1
1. Build all components
2. Run groucho — all existing functionality works
3. All messages use new 18-byte header
4. Named bindings work (negative session/surface IDs)

### Phase 2
1. Close veneer window — should NOT respawn
2. groucho receives CLOSE_LAST → sends CMD_QUIT → exits
3. Face receives CLOSE_GONE → exits cleanly
4. No zombie processes
5. Multi-surface app: close one window → other stays
6. Timeout: close window, app doesn't respond → face exits
7. Shared veneer: groucho + fonzie → one veneer, both work

### Phase 3
1. Two apps establish cross-app connection
2. App A reads App B's exposed vars
3. App A writes to App B's accepted vars
4. App A sends signal to App B
5. Named binding: App A references App B by name
