# Wire Protocol Restructure

Flat command bytes. 4-byte small header. Jump table dispatch.

`CMD_EXPANDED = 255` (unsigned) is reserved forever.
No layout exists behind it. Every other byte is a flat command value.
See "Rethink plan" below for the live plan; the sections under
"Small Header" are the current protocol reference.
"HISTORY — Rethink inputs" is the post-mortem, not the spec.

---

## HISTORY — Rethink inputs (2026-07-19 discussion)

> Not a spec. Why the expanded-header design died, and which
> pieces were kept. Live protocol: "Small Header" onward.
> Live plan: "Rethink plan". Zones and the private-space policy
> below were promoted to Standing constraints — those are the
> live rule; this section is only their origin.

The expanded-header design (signed session/surface routing, flags byte,
seq numbers, corr_id) was the product of heavy revision and planning —
designed against real *conceived* requirements: sasquatch worker chains,
dexterity relay mesh, replay-without-timelogs, stateless request/response.
Verdict: **over-engineered premature optimisation.** It never reached the
wire, and the flat restructure (f83d5e9) correctly retired it.

### Old Expanded Header record (DEAD)

```
[cmd:i8][session:i32][surface:i16][flags:u8][seq:i32][corr_id:i16] → 16 bytes
```

Never shipped. Only `CMD_EXPANDED = 255` survived it.
No layout exists behind that value. Committee owns any successor.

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

### Command byte zones (origin of the Standing constraint)

All unsigned. Three zones, each with a clear owner:

```
0x00–0xDF   Facade commands (flat scheme; 76 defined today, highest 0x71;
            148 free values inside this range — growth room is ample)
0xE0–0xFE   Private — unowned space (see below); 31 values
0xFF        CMD_EXPANDED — reserved forever, no layout behind it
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

### Doc drift to fix when the rethink starts — DONE (Stage 1)

- `sasquatch.md` still specifies the OLD type/sub 16-byte header
  (`[type][session][sub][flags]...`) — it was never updated for the flat
  restructure. Rewrite its wire section from scratch; don't reconcile.
- `serendipities/wire-protocol.md` documents the expanded stub as if current
  (signed routing, two-level dispatch, flags/seq/corr sections, 16-byte parse
  examples, phantom 0xF8 private range). Needs a rewrite pass — pending this
  rethink's outcome.

---

## Rethink plan (2026-12-19)

The working plan for this rethink.
Below it: the flat protocol reference, kept current in Stage 1.
Above it: why the old design died, kept as a warning.

### Standing constraints (decided — not reopened)

The command byte is unsigned, always.
`CMD_EXPANDED = 255` is reserved forever and is never a real command.
It is a value reservation only — no layout exists behind it.
Any future expanded header is a Committee negotiation.
The zone line is fixed from day one:
`0x00–0xDF` Facade commands, `0xE0–0xFE` private-unowned, `0xFF` reserved.
The private-space policy above is one rule over three layers and is
not negotiable here.
The 4-byte small header is the only header that exists.
The old 16-byte layout is dead; only the selector value survives it.
Scope is wire framing, command catalog, and handshake.
Not transports. Not widget opcodes. Not blueprint syntax.

### Topology the wire must serve

Three peers, one broker, two introduced pairs:

```
   app  ←── bind socket ──→  facaded  ←── face socket ──→  face
   app  ←─────────────── direct data path ──────────────→  face
```

The broker is a matchmaker, then out of the data path.
Vars and signals travel the direct path; the broker never relays them.
State ownership the wire must respect:
the broker owns sessions, surfaces, blueprints, and vars of record;
the app owns its logic and its bind cache;
the face owns render state per (session, surface) pair.
Surface ids are session-local. Nothing is global. Topology A holds.
Peer/remote (N2) is a transport-level bridge;
it must not fork the command catalog into a second dialect.

Message classes — what each input is allowed to mean:
handshake (identity, capabilities, ready);
lifecycle (surface open/close/reopen, session quit);
data (var get/set/list, signals — the hot path);
admin (store mutations, prefs, fonts, i18n, face switch);
state (the STATE_* replies to admin queries);
private (0xE0–0xFE, never interpreted by standard components).

### Answers (settled 2026-12-19)

1. Capability checking: widget-opcode level, gated by the Broker.
   A face never sees an unsupported public opcode — the broker filters
   before dispatch. (The "& app implied" extension is tentative, the
   question mark stays with it. See `capability_checking.md`.)
2. HELLO payload: current is sufficient for the demo.
   An expanded HELLO is a Committee decision, not ours.
3. Catalog audit (our call): gaps 0x03–0x06 stay unassigned as
   history. No renumbering — 157 free values remain in the Facade
   zone. LAST_SURFACE stays in the catalog, deprecated-but-present;
   SURFACE_CLOSED + REOPEN_* are its shipping replacement.
4. Expanded header: **reserve the value 255 only.** No layout exists.
   The expanded header, if ever born, is negotiated by the Committee.
5. Peer/remote wire commands: unknown, parked. No answer invented.
   Unscheduled until a named consumer appears.
6. Error vocabulary: unknown, parked. Same rule.
   A capability refusal is the first likely driver; not yet real.

### Implementation plan (this is the work order)

Status: Stage 1 ✅ Stage 2 ✅ Stage 3 parked Stage 4 ✅ Stage 5 ✅

Stage 1 — Catalog truth in this file (no code). ✅
- Command Map: delete the Cross-app block (0x03–0x06).
  Note 0x03–0x06 and 0x55–0x56 as unassigned history.
- Delete the "Expanded Header (stubbed, 16 bytes)" section.
  Replace with: 255 = CMD_EXPANDED, reserved forever, no layout,
  Committee negotiates if ever.
- Small Header section: drop the "negative cmd byte" paragraph;
  cmd is unsigned, 255 selects a reserved non-header.
- Implementation Phases: delete the cross-app row.
- Files Modified / Verification: strike cross-app entries.
- Fix doc drift listed above (sasquatch.md wire section rewritten
  from scratch; serendipities/wire-protocol.md reserve-only pass).

Stage 2 — Framing cleanup in code (the commit boundary). ✅
- `facade/src/com/wire.h`: delete WIRE_HEADER_EXPANDED (16) and
  the expanded-layout block from the header comment. Add
  `CMD_EXPANDED 0xFF` — reserved forever, never a real command.
  Document zones: 0x00–0xDF Facade / 0xE0–0xFE private / 0xFF reserved.
- Every parse site: kill the signed selector (`int8_t cmd_raw`,
  `cmd_raw < 0`). cmd is unsigned u8 everywhere. Explicit
  `cmd == CMD_EXPANDED` check: log "reserved, no expanded header"
  and drop. Sites: facaded.c BIND/FACE/QUIC paths (~L492/546/598),
  peer.c:527, bind_recv.c:296, face_cmd.c drain_cmd, face_data.c:16.
- Unassigned command values: drop with the existing unknown-cmd
  log. Zone asserts at dispatch (Facade < 0xE0, private errors
  loudly per the policy above).
- Bind dispatch reshaped in the same pass — state_change.md
  Stage 2 rides along (facade/src/state/bind_sm.c; `bind_state_t`
  and its raw assignments die).
- Cross-app: already excised (9ab1d48). Nothing purely related to
  it remains in code; if a residue is found, delete it.

Stage 3 — Handshake/capabilities: **deferred.**
Capability mechanism exists only as the settled direction in
`capability_checking.md`. No wire command until the Committee or a
named consumer. Do not invent.

Stage 4 — Doc close-out (after Stage 2 lands). ✅
sasquatch.md and serendipities/wire-protocol.md as per Stage 1.
Mark the historical sections of this file (Rethink inputs, old
Expanded Header record) clearly as history.

Stage 5 — Verification. ✅
Full suite, lifecycle gate, golden wire-trace test:
HELLO → REGISTER → NEW_SURFACE → VAR_SET → CLOSE bytes match the
catalog table exactly. Confirm no site still reinterprets the cmd
byte as signed.
Golden: `test/golden/test_wire_trace.c` (wired as `tools/test.sh golden`).

### Sequencing

Stage 1 (docs) then Stage 2 (code) is the work order.
Stage 2 is the commit boundary.
Stages 3 and 5 follow; nothing in them gates 1 and 2.
No field ships without a named consumer.
No layout ships without the Committee.

---

## Small Header (the only header, 4 bytes)

```
[cmd:u8][session:u16][surface:u8] [payload...]
```

| Field | Size | Purpose |
|-------|------|---------|
| cmd | 1 byte | Command (unsigned u8; 255 = CMD_EXPANDED, reserved) |
| session | 2 bytes | Session ID (uint16) |
| surface | 1 byte | Surface ID (uint8) |
| payload | variable | Command-specific data |

The cmd byte is unsigned, always.
255 selects a reserved non-header — CMD_EXPANDED.
It is never a real command.

---

## CMD_EXPANDED (0xFF) — reserved forever

A value reservation only. No layout exists behind it.
Any future expanded header is a Committee negotiation.
Receivers log "reserved, no expanded header" and drop.

The old 16-byte layout is dead history (see "HISTORY — Rethink inputs").
Only the selector value 255 survived it.

---

## Command Map

Flat unsigned byte values. No family+sub hierarchy. Each command is
one unique byte. Contiguous ranges for easy bounds checking.
Zones: `0x00–0xDF` Facade / `0xE0–0xFE` private / `0xFF` reserved.

```
Set          First   Last    Count
──────────────────────────────────
System       0x00    0x02      3
OK           0x10    0x1A     11
Face         0x20    0x2A     11
Surface      0x30    0x3B     12
Var          0x40    0x43      4
Admin        0x44    0x58     19
Signal       0x59    0x5A      2
Config       0x60    0x60      1
State        0x61    0x6B     11
Blueprint    0x70    0x71      2
──────────────────────────────────
Total                     76
CMD_COUNT = 0x73 (115)
```

Admin spans 0x44–0x58 with 0x55–0x56 unassigned (19 defined).

### Unassigned history

Values left open on purpose. No renumbering.

| Range | Was | Status |
|-------|-----|--------|
| 0x03–0x06 | CROSSAPP_* | Removed. Stay unassigned. |
| 0x55–0x56 | DECLARE_* | Removed. Stay unassigned. |

### System (0x00–0x02)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x00 | HELLO | App→Broker | OK_HELLO |
| 0x01 | QUIT | App→Broker | OK_QUIT |
| 0x02 | SHUTDOWN | App→Broker | OK_SHUTDOWN |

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

### Face (0x20–0x2A)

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
| 0x28 | FACE_SESSIONS | Face→Broker | FACE_SESSIONS |
| 0x29 | FACE_ATTACH | Face→Broker | FACE_ATTACH |
| 0x2A | FACE_RELEASE | Face→Broker | FACE_RELEASE |

### Surface (0x30–0x3B)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x30 | NEW_SURFACE | Broker→Face | FACE_READY |
| 0x31 | CLOSE | Bidirectional | CLOSE_ACK |
| 0x32 | CLOSE_ACK | Bidirectional | — |
| 0x33 | LAST_SURFACE | Broker→App | QUIT or REGISTER (deprecated) |
| 0x34 | SURFACE_GONE | Broker→Face | — |
| 0x35 | REGISTER | App→Broker | OK_SURFACE |
| 0x36 | INIT | Broker→Face | FACE_READY |
| 0x37 | SURFACE_CLOSED | Broker→App | — |
| 0x38 | REOPEN_REQUEST | App→Broker | PROMPT_REOPEN |
| 0x39 | PROMPT_REOPEN | Broker→Face | REOPEN_RESULT |
| 0x3A | REOPEN_RESULT | Face→Broker | — |
| 0x3B | HIDE_SURFACE | Broker→Face | — |

LAST_SURFACE is deprecated-but-present.
SURFACE_CLOSED + REOPEN_* are its shipping replacement.

### Var (0x40–0x43)

| Cmd | Name | Dir | Ack |
|-----|------|-----|-----|
| 0x40 | VAR_SET | Broker→Face | — |
| 0x41 | VAR_GET | App→Broker | VAR_SET |
| 0x42 | VAR_DELETE | Broker→Face | — |
| 0x43 | VAR_LIST | App→Broker | STATE_VARS |

### Admin (0x44–0x58)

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
| 0x55 | — | unassigned (was DECLARE_EXPOSED) | — |
| 0x56 | — | unassigned (was DECLARE_ACCEPTED) | — |
| 0x57 | SET_STYLE | App→Broker | STATE_ACK |
| 0x58 | SET_I18N | App→Broker | STATE_ACK |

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
uint8_t cmd = p[0];
if (cmd == CMD_EXPANDED) {
    /* reserved forever — no expanded header exists */
    log_warn("CMD_EXPANDED reserved, no expanded header");
    break;
}
if (cmd >= CMD_COUNT || !handlers[cmd]) { log_warn(...); break; }
handlers[cmd](m, handle, session_id, surface_id, payload, payload_len);
```

---

## Implementation Phases

| Phase | What | Status |
|-------|------|--------|
| 1 | Wire protocol: 4-byte header, flat commands | ✅ DONE |
| 2 | Surface close lifecycle (three-body) | ✅ DONE |
| 4 | Remote transport (QUIC, Dexterity) | future |
| 5 | SubSurface widget (embedded sessions) | future |
| 6 | Sasquatch integration (multi-user) | future |
| 7 | Meta-tools and protocol observability | future |

Phase 3 (inter-app) is gone — cross-app excised (9ab1d48).
0x03–0x06 stay unassigned.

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
- `facade/src/facaded/admin/admin_cmd.c` — admin_handlers jump table, flat CMD_*
- `facade/src/facaded/admin/admin_state.c` — state_handlers jump table, flat CMD_STATE_*

### bind library
- `facade/src/bind/bind.h` — `facade_state_fn(b, cmd, payload, len, ud)`
- `facade/src/bind/bind_internal.h` — `bind_build_msg(cmd, session, surface, ...)`
- `facade/src/bind/bind.c` — 4-byte header in bind_build_msg, flat CMD_FACE_*
- `facade/src/bind/bind_recv.c` — 4-byte header parsing, flat CMD_* dispatch
- `facade/src/bind/bind_admin.c` — send_admin_cmd(cmd, ...), flat CMD_*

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

The diagram shows the deprecated LAST_SURFACE path.
Shipping replacement: SURFACE_CLOSED (app decides) + REOPEN_*.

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

### Phase 3 — struck (cross-app removed)
No inter-app verification. 0x03–0x06 stay unassigned.
