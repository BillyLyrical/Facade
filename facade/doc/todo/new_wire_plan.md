# Wire Protocol Restructure

Flat command bytes. 4-byte small header. Jump table dispatch.

A negative command byte selects the expanded 16-byte header (stubbed
for future/sasquatch use). Positive = small, negative = expanded.

---

## Rethink inputs (2026-07-19 discussion)

The expanded-header design (signed session/surface routing, flags byte,
seq numbers, corr_id) was the product of heavy revision and planning —
designed against real *conceived* requirements: sasquatch worker chains,
dexterity relay mesh, replay-without-timelogs, stateless request/response.
Verdict: **over-engineered premature optimisation.** It never reached the
wire, and the flat restructure (f83d5e9) correctly retired it. This file's
expanded-header sections below are kept as a historical record, not a spec.

### Why each field failed to earn its place

- **seq** — ordered itself away. NNG pair sockets and QUIC both deliver
  ordered, reliable, length-framed messages; seq-in-header only pays on an
  unordered transport, which Facade doesn't have. Replay-without-timelogs
  was also solved *better* by a different mechanism: the bind-lib var cache
  + OK_SURFACE replay covers state recovery without any per-message
  sequencing. Seq would only help event-history (signal streams), which
  nothing consumes.
- **signed session/surface routing** — designed for sasquatch/dexterity,
  both still proposals, and dexterity's later control-plane/data-plane split
  (E2E encryption + trust levels) doesn't need signed ID-space semantics at
  all. Routing policy encoded in ID signs, for relays whose requirements
  were imagined before the relay devs were canvassed.
- **corr_id** — dissolved by flat-command design: every request already knows
  its reply opcode (VAR_GET→reply, CROSSAPP_VAR_GET→reply, admin→STATE_ACK).
  Generic correlation is the mechanism for anonymous requests; the closed
  catalog says there are none.
- **flags bits** — the specific bits (priority/ack-required/recorded/
  injected/compressed/batch/trace) pre-committed observability semantics no
  consumer asked for. Observability today is logging, not protocol.

### What to keep from the old design

1. **The two-header escape hatch — but unsigned.** DROP the signed-cmd-byte
   selector (int8 reinterpretation at dispatch). Instead: cmd stays u8
   everywhere, and an explicit reserved value selects the expanded header —
   `CMD_EXPANDED = 255`, reserved forever, never a real command. Same cost
   (one jump-table slot + one comparison), but uniform unsigned typing, no
   "is this byte a selector?" question, and 254 values left for everything
   else instead of burning all of 0x80–0xFF on the hatch.
2. **flags-as-a-concept** — the door stays open for observability metadata
   to ride in-header later; the pre-committed bit assignments do not.
3. **The revision discipline.** The lesson of f83d5e9 is not "don't plan" —
   it's "plan against consumers, not imagined ones."

### Command byte zones (proposed)

All unsigned. Three zones, each with a clear owner:

```
0x00–0xDF   Facade commands (flat scheme; 83 defined today, highest 0x71;
            ~157 free values inside this range — growth room is ample)
0xE0–0xFE   Private — unowned space (see below); 31 values
0xFF        CMD_EXPANDED — reserved forever, selects expanded header
```

**The 0x00–0xDF / 0xE0–0xFE boundary is FIXED from day one.** Facade must not
grow into 0xE0+ later — the private reservation is only honest if the line
holds. (Going unsigned bought the headroom to draw this line generously;
hoarding it next to the escape hatch would waste that.)

### Private space policy (0xE0–0xFE commands; opcodes >1,000,000)

"Private" means **not Facade's** — unowned space for private users/groups
(dev teams, corporate server rooms), NOT app-scoped routing. The rules:

- Facade guarantees nothing about uniqueness or portability in this space.
  Groups coordinate their own private opcodes internally; keeping them out of
  public spaces is the group's job.
- **Standard Facade components (broker, face lib) ERROR on unexpected private
  opcode/command encounters.** They never guess, never forward-and-hope. A
  private message only works end-to-end when both endpoints are private-aware
  — which by definition means the same dev group. Cross-group collisions
  become loud errors, not silent misinterpretation.
- This is ONE rule covering three layers: widget opcodes >1,000,000, property
  opcodes >1,000,000 (see `../vision.md`), and wire commands 0xE0–0xFE. State
  it once, reference it everywhere.

### Sequencing rule for the rethink

Requirements-from-imagination is what killed v1. The rethink should be
driven by post-demo dev canvassing (what remote/multi-user actually needs,
safely) — meshes with sasquatch.md, dexterity.md, scale.md reworks. The only
pre-committed pieces of any successor are the header-selector value (255) and
the private-space policy above.

When the rethink lands, take state_change.md Stage 2 with it (bind SM):
bind_recv.c dispatch is exactly what the rethink reshapes, and `bind_state_t`
dies with that pass. The face half is already done — handlers live in
facade/src/state/face_sm.c.

### Doc drift to fix when the rethink starts

- `sasquatch.md` still specifies the OLD type/sub 16-byte header
  (`[type][session][sub][flags]...`) — it was never updated for the flat
  restructure. Rewrite its wire section from scratch; don't reconcile.
- `serendipities/wire-protocol.md` documents the expanded stub as if current
  (signed routing, two-level dispatch, flags/seq/corr sections, 16-byte parse
  examples, phantom 0xF8 private range). Needs a rewrite pass — pending this
  rethink's outcome.

---

## Small Header (current, 4 bytes)

```
[cmd:u8][session:u16][surface:u8] [payload...]
```

| Field | Size | Purpose |
|-------|------|---------|
| cmd | 1 byte | Command (0–126 for small header) |
| session | 2 bytes | Session ID (uint16) |
| surface | 1 byte | Surface ID (uint8) |
| payload | variable | Command-specific data |

**Negative cmd byte** (127–255 as int8_t: −128 to −1) selects
expanded 16-byte header. Stubbed — logs warning and drops message.

---

## Expanded Header (stubbed, 16 bytes)

```
[cmd:i8][session:i32][surface:i16][flags:u8][seq:i32][corr_id:i16] [payload...]
```

| Field | Size | Purpose |
|-------|------|---------|
| cmd | 1 byte | Negative = expanded header |
| session | 4 bytes | Signed. +routable, −local-only |
| surface | 2 bytes | Signed. +forward, −backward |
| flags | 1 byte | Per-message boolean flags |
| seq | 4 bytes | Per-source sequence number |
| corr_id | 2 bytes | Request/response correlation |

---

## Command Map

Flat byte values, 0–126. No family+sub hierarchy. Each command is
one unique byte. Contiguous ranges for easy bounds checking.

```
Set          First   Last    Count
──────────────────────────────────
System       0x00    0x02      3
Cross-app    0x03    0x06      4
OK           0x10    0x1A     11
Face         0x20    0x27      8
Surface      0x30    0x36      7
Var          0x40    0x43      4
Admin        0x44    0x56     19
Signal       0x59    0x5A      2
Config       0x60    0x60      1
State        0x61    0x6B     11
Blueprint    0x70    0x71      2
──────────────────────────────────
Total                     72
CMD_COUNT = 0x73 (115)
```

### System (0x00–0x02)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x00 | HELLO | App→Broker | OK_HELLO |
| 0x01 | QUIT | App→Broker | OK_QUIT or LAST_SURFACE |
| 0x02 | SHUTDOWN | App→Broker | OK_SHUTDOWN |

### Cross-app (0x03–0x06)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x03 | CROSSAPP_CONNECT | App→App | — |
| 0x04 | CROSSAPP_VAR_GET | App→App | CROSSAPP_VAR_SET |
| 0x05 | CROSSAPP_VAR_SET | App→App | — |
| 0x06 | CROSSAPP_SIGNAL | App→App | — |

### OK (0x10–0x1A)

| Cmd | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x10 | OK | Broker→App | Generic ack |
| 0x11 | ERROR | Broker→App | Generic error |
| 0x12 | OK_HELLO | Broker→App | Ack for HELLO |
| 0x13 | OK_SURFACE | Broker→App | Ack for REGISTER |
| 0x14 | OK_READY | Broker→App | Session ready |
| 0x15 | OK_SHUTDOWN | Broker→App | Ack for SHUTDOWN |
| 0x16 | OK_QUIT | Broker→App | Ack for QUIT |
| 0x17 | OK_BLUEPRINT | Broker→App | Blueprint ack |
| 0x18 | ERROR_DENIED | Broker→App | Permission denied |
| 0x19 | ERROR_PARSE | Broker→App | Blueprint parse error |
| 0x1A | ERROR_SPAWN | Broker→App | Face spawn failed |

### Face (0x20–0x27)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x20 | FACE_HELLO | Face→Broker | OK_HELLO |
| 0x21 | FACE_READY | Face→Broker | — |
| 0x22 | FACE_SIGNAL | Face→Broker | — |
| 0x23 | FACE_VAR | Face→Broker | — |
| 0x24 | FACE_LOG | Face→Broker | — |
| 0x25 | FACE_CRASHED | Face→Broker | — |
| 0x26 | CAPTURE_REQUEST | App→Face | CAPTURE_IMAGE |
| 0x27 | CAPTURE_IMAGE | Face→App | — |

### Surface (0x30–0x36)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x30 | NEW_SURFACE | Broker→Face | FACE_READY |
| 0x31 | CLOSE | Bidirectional | CLOSE_ACK |
| 0x32 | CLOSE_ACK | Bidirectional | — |
| 0x33 | LAST_SURFACE | Broker→App | QUIT or REGISTER |
| 0x34 | SURFACE_GONE | Broker→Face | — |
| 0x35 | REGISTER | App→Broker | OK_SURFACE |
| 0x36 | INIT | Broker→Face | FACE_READY |

### Var (0x40–0x43)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x40 | VAR_SET | Broker→Face | — |
| 0x41 | VAR_GET | App→Broker | VAR_SET |
| 0x42 | VAR_DELETE | Broker→Face | — |
| 0x43 | VAR_LIST | App→Broker | STATE_VARS |

### Admin (0x44–0x56)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x44 | ADD_BLUEPRINT | App→Broker | STATE_ACK |
| 0x45 | REMOVE_BLUEPRINT | App→Broker | STATE_ACK |
| 0x46 | SAVE_BLUEPRINT | App→Broker | STATE_ACK |
| 0x47 | ADD_FACE | App→Broker | STATE_ACK |
| 0x48 | REMOVE_FACE | App→Broker | STATE_ACK |
| 0x49 | SET_DEFAULT_FACE | App→Broker | STATE_ACK |
| 0x4A | SET_PREF | App→Broker | STATE_ACK |
| 0x4B | REGISTER_LOGIC | App→Broker | STATE_ACK |
| 0x4C | REMOVE_LOGIC | App→Broker | STATE_ACK |
| 0x4D | ADD_TRANSLATION | App→Broker | STATE_ACK |
| 0x4E | SET_LANGUAGE | App→Broker | STATE_ACK |
| 0x4F | CLEAR_CACHE | App→Broker | STATE_ACK |
| 0x50 | IMPORT_I18N | App→Broker | STATE_ACK |
| 0x51 | SET_FONT | App→Broker | STATE_ACK |
| 0x52 | SWITCH_FACE | App→Broker | STATE_ACK |
| 0x53 | RELOAD_BLUEPRINT | App→Broker | STATE_ACK |
| 0x54 | ADMIN_CLOSE_SURFACE | App→Broker | STATE_ACK |
| 0x55 | DECLARE_EXPOSED | App→Broker | STATE_ACK |
| 0x56 | DECLARE_ACCEPTED | App→Broker | STATE_ACK |

### Signal (0x59–0x5A)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x59 | SIGNAL_SEND | Broker→Face | — |
| 0x5A | SIGNAL | Face→Broker | — |

### Config (0x60)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x60 | CONFIG | Broker→Face | — |

### State (0x61–0x6B)

| Cmd | Name | Dir | Purpose |
|-----|------|-----|---------|
| 0x61 | STATE_ACK | Broker→App | Command acknowledgement |
| 0x62 | STATE_BLUEPRINTS | Broker→App | List of blueprints |
| 0x63 | STATE_FACES | Broker→App | List of faces |
| 0x64 | STATE_LOGICS | Broker→App | App→face bindings |
| 0x65 | STATE_PREFS | Broker→App | Face preferences |
| 0x66 | STATE_REFRESH | Broker→App | Trigger state refresh |
| 0x67 | STATE_LANGUAGES | Broker→App | Available languages |
| 0x68 | STATE_TRANSLATIONS | Broker→App | Translation entries |
| 0x69 | STATE_FONTS | Broker→App | Installed fonts |
| 0x6A | STATE_SESSIONS | Broker→App | Active sessions |
| 0x6B | STATE_VARS | Broker→App | All vars |

### Blueprint (0x70–0x71)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x70 | SEND_BLUEPRINT | App→Broker | OK_BLUEPRINT |
| 0x71 | USE_BLUEPRINT | App→Broker | OK_BLUEPRINT |

---

## Jump Table Dispatch

```c
typedef int (*cmd_handler_t)(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len);

static cmd_handler_t handlers[CMD_COUNT] = {
    [CMD_HELLO]  = handle_hello,
    [CMD_QUIT]   = handle_quit,
    // ...
};

// Dispatch
int8_t cmd_raw = (int8_t)p[0];
if (cmd_raw < 0) { /* expanded header stub */ break; }
uint8_t cmd = (uint8_t)cmd_raw;
if (cmd >= CMD_COUNT || !handlers[cmd]) { log_warn(...); break; }
handlers[cmd](m, handle, session_id, surface_id, payload, payload_len);
```

---

## Implementation Phases

| Phase | What | Status |
|-------|------|--------|
| 1 | Wire protocol: 4-byte header, flat commands | ✅ DONE |
| 2 | Surface close lifecycle (three-body) | ✅ DONE |
| 3 | Inter-app communication (facaded relay) | 🔄 IN PROGRESS |
| 4 | Remote transport (QUIC, Dexterity) | future |
| 5 | SubSurface widget (embedded sessions) | future |
| 6 | Sasquatch integration (multi-user) | future |
| 7 | Meta-tools and protocol observability | future |

---

## Files Modified (Phase 1 — flat commands)

### Core wire layer
- `facade/src/com/wire.h` — Flat CMD_* constants, CMD_COUNT=114, TAG_* via opcodes.h
- `facade/src/com/message.h` — `msg_buf_t msg_begin(cmd, session, surface)`, 4-byte header
- `facade/src/com/message.c` — Implementation
- `facade/src/com/socket.h/c` — event_pipe_t abstraction
- `facade/src/com/log.c` — Centralized logging

### facaded
- `facade/src/facaded/facaded.c` — Jump tables (bind_handlers, face_handlers), 4-byte parsing
- `facade/src/facaded/session/session.c` — msg_begin calls
- `facade/src/facaded/session/face_handlers.c` — msg_begin calls
- `facade/src/facaded/session/surface.c` — msg_begin calls
- `facade/src/facaded/session/crossapp.c` — Flat CMD_CROSSAPP_* dispatch
- `facade/src/facaded/admin/admin_cmd.c` — admin_handlers jump table, flat CMD_*
- `facade/src/facaded/admin/admin_state.c` — state_handlers jump table, flat CMD_STATE_*

### bind library
- `facade/src/bind/bind.h` — `facade_state_fn(b, cmd, payload, len, ud)`
- `facade/src/bind/bind_internal.h` — `bind_build_msg(cmd, session, surface, ...)`
- `facade/src/bind/bind.c` — 4-byte header in bind_build_msg, flat CMD_FACE_*
- `facade/src/bind/bind_recv.c` — 4-byte header parsing, flat CMD_* dispatch
- `facade/src/bind/bind_admin.c` — send_admin_cmd(cmd, ...), flat CMD_*
- `facade/src/bind/bind_crossapp.c` — Flat CMD_CROSSAPP_*, CMD_DECLARE_*

### face library
- `facade/src/face/face_cmd.c` — 4-byte header parsing, flat CMD_NEW_SURFACE/CLOSE/CLOSE_ACK/VAR_SET/SIGNAL_SEND/CONFIG
- `facade/src/face/face_data.c` — 4-byte header parsing, flat CMD_FACE_SIGNAL/CMD_FACE_VAR
- `facade/src/face/face.c` — Removed unused send_to_facaded

### apps
- `apps/groucho/main.c` — on_state callback: (b, cmd, payload, len, ud)
- `apps/fonzie/main.c` — on_state callback: (b, cmd, payload, len, ud)

### bindings
- `bindings/python/_facade_bind.c` — state_trampoline updated

### parse
- `facade/src/facaded/parse/parser.h` — includes opcodes.h
- `facade/src/facaded/parse/emitter.c` — removed duplicate TAG_* defines

---

## Three-Body Protocol

### Full lifecycle

```
APP                        FACADED                    FACE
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

### Close lifecycle

```
FACE                      FACADED                    APP
  │                          │                         │
  │── CLOSE ────────────────→│                         │
  │                          │── LAST_SURFACE ────────→│
  │                          │                         │ (decide:
  │                          │                         │  quit? new surface?)
  │                          │←── QUIT or REGISTER ────│
  │                          │                         │
  │←── CLOSE_ACK ────────────│                         │
  │   or NEW_SURFACE ────────│ (if new surface)        │
  │                          │                         │
  │── FACE_READY ───────────→│ (if new surface)        │
  │── SURFACE_GONE ─────────→│ (if quit)               │
  │   (face exits)           │── OK_QUIT ─────────────→│
  │                          │   (session ends)        │
```

---

## Verification

### Phase 1
- [x] Build all components (facaded, face, bind, apps)
- [x] Flat CMD_* constants, no SUB_*
- [x] 4-byte small header in all message paths
- [x] Jump table dispatch (BIND, FACE, QUIC, admin, state)

### Phase 2
- [x] Close veneer window — does NOT respawn
- [x] groucho receives LAST_SURFACE → sends QUIT → exits
- [x] Face receives SURFACE_GONE → exits cleanly
- [x] No zombie processes

### Phase 3
- [ ] Two apps establish cross-app connection
- [ ] App A reads App B's exposed vars
- [ ] App A writes to App B's accepted vars
- [ ] App A sends signal to App B
- [ ] Crash recovery: App B crashes → App A gets CLOSE notification
