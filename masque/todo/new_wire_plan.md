# Respawn Bug + Wire Protocol Restructure

## Problem

When the user closes the veneer window, masqued respawns it.
The face exits before masqued processes the close message.

## Current Architecture (from docs)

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

### Face library internals
```c
struct face_surface {
    uint16_t surface_id;
    int      app_fd;        // direct connection to app
    // ... bindings, widget tree, etc.
};
```

### Why the current model breaks with shared faces

If one veneer handles multiple apps:
- App A (session=1) connects to veneer's listen socket
- App B (session=2) connects to veneer's listen socket
- veneer receives signals — but which session? Which surface?
- No way to tell without session_id + surface_id on the wire

## Wire Protocol Sanity Check

### What MUST change

The wire header MUST carry both session_id and surface_id.

**Why:** One veneer process handles multiple apps. The data channel
(app ↔ face) is direct — masqued isn't in the path. Without
session_id on the wire, veneer can't route messages to the correct
session.

**New format:**
```
[type:u8] [session_id:u32] [surface_id:u16] [payload...]
```
7 bytes header. Downside: 4 extra bytes per message. Upside: explicit
routing, no implicit connection model.

### What stays the same

- The two-channel architecture (command + data)
- The handoff model (app connects directly to face)
- The message types (existing opcodes)
- The value type tags (TAG_STRING, TAG_INT, etc.)
- The face library API (callbacks, event loop)

### What changes

- `msg_begin()` — new signature: `(type, session_id, surface_id)`
- `bind_build_msg()` — same change
- All message parsers — extract session_id from header
- All message handlers — use session_id for routing
- Face library — track session_id per surface
- Facades — route callbacks by session_id + surface_id

### Migration: backward compatibility NOT needed

This is a breaking change. All components must be rebuilt together.
No version negotiation, no fallback. Just update everything.

## Files to Modify (Phase 1: Wire Protocol)

### Core wire layer
| File | Change |
|------|--------|
| `masque/src/com/wire.h` | Header: `[type:u8][session_id:u32][surface_id:u16]` |
| `masque/src/masqued/masqued.c` | `msg_begin(type, session_id, surface_id)` |
| `masque/src/masqued/masqued.h` | Message parsing structs: add session_id |

### masqued (broker)
| File | Change |
|------|--------|
| `masque/src/masqued/masqued.c` | Event loop dispatch: extract session_id from header, pass to handlers |
| `masque/src/masqued/session/session.c` | Parse session_id from incoming messages |
| `masque/src/masqued/session/face_handlers.c` | Parse session_id from face messages |
| `masque/src/masqued/session/surface.c` | Include session_id in outgoing messages |
| `masque/src/masqued/admin/admin_cmd.c` | Include session_id in admin responses |
| `masque/src/masqued/admin/admin_state.c` | Include session_id in state responses |
| `masque/src/masqued/spawn.c` | Pass session_id to spawned faces |

### bind library (app-facing)
| File | Change |
|------|--------|
| `masque/src/bind/bind.c` | `bind_build_msg(type, session_id, surface_id, ...)` |
| `masque/src/bind/bind_internal.h` | Message building: include session_id |
| `masque/src/bind/bind_recv.c` | Extract session_id from header, route by session+surface |
| `masque/src/bind/bind_admin.c` | Include session_id in admin commands |

### face library (facade-facing)
| File | Change |
|------|--------|
| `masque/src/face/face_cmd.c` | Extract session_id from masqued messages |
| `masque/src/face/face_data.c` | Extract session_id from app messages, route correctly |
| `masque/src/face/face_internal.h` | Add session_id to surface struct |
| `masque/src/face/face_tree.c` | Pass session_id through tree parsing |

### facades
| File | Change |
|------|--------|
| `facades/veneer/main.c` | Route callbacks by session_id + surface_id |
| `facades/rapture/main.c` | Same |
| `facades/waxeye/main.c` | Same |

## Files to Modify (Phase 2: Surface Close Lifecycle)

### New wire commands
| File | Change |
|------|--------|
| `masque/src/com/wire.h` | `MSG_LAST_SURFACE` (41), `MSG_SURFACE_GONE` (42) |
| `masque/src/masqued/masqued.h` | `SURFACE_CLOSING` state |

### masqued
| File | Change |
|------|--------|
| `masqued/src/masqued/session/face_handlers.c` | `FACE_CLOSE`: send ACK, check if last surface, notify app |
| `masqued/src/masqued/session/session.c` | `CLOSE_SURFACE`: CLOSING state, don't kill face immediately |
| `masqued/src/masqued/session/face_handlers.c` | `FACE_DISCONNECT`: if CLOSING/DEAD, don't respawn |

### facades
| File | Change |
|------|--------|
| `facades/veneer/main.c` | Wait for ACK + instructions before exiting, configurable timeout |

### bind library
| File | Change |
|------|--------|
| `masque/src/bind/bind.h` | `masque_bind_on_last_surface()` callback |
| `masque/src/bind/bind_recv.c` | Handle `MSG_LAST_SURFACE` from broker |

## State Machine

```
Surface states:
  INIT → WAITING_FACE → WAITING_READY → RUNNING → CLOSING → DEAD

CLOSING (new):
  - Face sent CLOSE_SURFACE, ACK received
  - masqued sent MSG_LAST_SURFACE to app (if last surface)
  - Waiting for app decision (quit or new surface)
  - Timeout → DEAD → face can exit
```

## Implementation Order

1. **Phase 1**: Wire protocol restructure (session_id on wire)
   - Update wire.h
   - Update masqued send/receive
   - Update bind library send/receive
   - Update face library send/receive
   - Update facades
   - Test: all existing tests pass with new format

2. **Phase 2**: Surface close lifecycle
   - Add MSG_LAST_SURFACE, MSG_SURFACE_GONE, SURFACE_CLOSING
   - Update face close handler (ACK, last surface check)
   - Update face disconnect handler (no respawn on CLOSING/DEAD)
   - Update veneer (wait for ACK, timeout, exit protocol)
   - Add callback to bind library
   - Test: close window → no respawn, app quits cleanly

## Verification

1. Build all components
2. Run groucho — all existing functionality works
3. Close veneer window — should NOT respawn
4. groucho receives MSG_LAST_SURFACE → sends MSG_QUIT → exits
5. Face receives MSG_SURFACE_GONE → exits cleanly
6. No zombie processes
7. Test with multi-surface app: close one window → other stays
8. Test timeout: close window, app doesn't respond → face exits
9. Test shared veneer: groucho + fonzie → one veneer, both work

---

# Addendum: Inter-App Communication (Phase 3)

> Status: To be considered
> Source: `inter_app_comms.md`, `sasquatch.md`
> Depends on: Phase 1 (session_id on wire)

## Overview

Cross-app communication enables apps to talk to each other through
masqued-brokered connections. This is Phase 3 of the wire protocol
restructure — it builds on the session_id + surface_id header.

**Key insight:** Cross-app messages (MSG_CROSSAPP_*) need session_id
routing because App A and App B are in different sessions. Without
session_id on the wire, cross-app messaging doesn't work.

## New Wire Commands

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 80 | MSG_CROSSAPP_CONNECT | App→App | Initial connection, handshake |
| 81 | MSG_CROSSAPP_VAR_GET | App→App | Read a var from other app |
| 82 | MSG_CROSSAPP_VAR_SET | App→App | Write a var to other app |
| 83 | MSG_CROSSAPP_SIGNAL | App→App | Send signal to other app |

## Cross-App Routing

```
App A (session=1, surface=3) → MSG_CROSSAPP_VAR_SET
  → masqued receives, extracts session_id=1, surface_id=3
  → looks up cross-app target (App B, session=2)
  → forwards to App B with session_id=2
  → App B receives, routes to correct handler
```

The 7-byte header makes this trivial. No implicit connection model
needed. Each message carries full routing context.

## Use Cases

- **SubSurface** — embed another app's UI inside your window
- **Service apps** — file picker, clipboard, notifications
- **Admin monitoring** — groucho monitors other apps
- **App collaboration** — shared state between apps

## Security

- masqued enforces a per-app allowlist (configurable via groucho)
- Each app declares exposed/accepted vars via bind API
- Cross-app var reads are cached locally (push-based)

## Files to Modify

| File | Change |
|------|--------|
| `masque/src/com/wire.h` | Add MSG_CROSSAPP_* opcodes (80-83) |
| `masque/src/bind/bind.h` | Add cross-app API |
| `masque/src/bind/bind_crossapp.c` | New file: cross-app logic |
| `masque/src/masqued/session/crossapp.c` | New file: cross-app registry |
| `masque/src/masqued/masqued.h` | Add cross-app types |

## Relationship to Phase 1

Phase 1 adds session_id to the wire header. Phase 3 uses that
session_id for cross-app routing. Phase 3 is impossible without
Phase 1. Phase 1 enables Phase 3.

---

# Addendum: Remote Transport (Phase 4)

> Status: To be considered
> Source: `proxy.md`, `dexterity.md`
> Depends on: Phase 1 (session_id on wire)

## Overview

The wire protocol must work over remote transports (QUIC, SSH,
WebSocket, Dexterity relay). The session_id + surface_id header
enables this because routing is explicit — no reliance on connection
identity.

## Transport Stack

```
masqued A ←→ [session_id][surface_id][payload] ←→ masqued B
         ↓                                        ↑
      QUIC transport                       QUIC transport
      (local or remote)                    (local or remote)
```

The wire format is transport-agnostic. Whether over UDS, QUIC, SSH
tunnel, or Dexterity relay, the 7-byte header is the same.

## Relay and Dexterity

Dexterity operates at the QUIC packet level — it forwards encrypted
packets without decrypting. The wire format is invisible to Dexterity.
Dexterity routes based on QUIC connection metadata, not masque
message content.

**However**, for control-plane messages (Dexterity needs to understand
routing requests), the session_id in the header enables Dexterity to
make routing decisions without decrypting the data plane.

## WebSocket Fallback

For networks that block UDP:
```
App ──WSS──→ WebSocket proxy ──WSS──→ masqued
```

Same wire format, different transport. The 7-byte header works
identically over WebSocket frames.

## Multi-Hop Relay Chains

```
App (container)
  → Dexterity 1 (container host, public IP)
    → Dexterity 2 (internet relay)
      → Dexterity 3 (NAT gateway)
        → Facade (home laptop)
```

Each Dexterity only knows its neighbors. The 7-byte header is
forwarded intact — Dexterity doesn't parse it, just routes QUIC
packets.

## Files to Modify

| File | Change |
|------|--------|
| `masque/src/com/quic_transport.c` | Handle 7-byte header in QUIC transport |
| `masque/src/com/nng_transport.c` | Handle 7-byte header in NNG transport |
| `masque/todo/proxy.md` | Update relay protocol for new header |

---

# Addendum: SubSurface Widget (Phase 5)

> Status: To be considered
> Source: `inter_app_comms.md`
> Depends on: Phase 1 (session_id), Phase 3 (inter-app comms)

## Overview

SubSurface embeds another app's UI inside a parent app's window.
The embedded app is in a DIFFERENT session. The 7-byte header
enables SubSurface to work because the facade can route embedded
widget trees to the correct session.

## How SubSurface Uses Session Routing

```
Parent App (session=1, surface=1)
  → SubSurface widget embedded in parent's tree
  → masqued spawns Fonzie (session=2)
  → masqued sends embedded tree to parent's face
     with session_id=2, surface_id=embedded_surface_id
  → parent's face routes embedded widgets to session=2
  → signals from embedded widgets carry session_id=2
  → parent's face routes signals back to session=2
```

Without session_id on the wire, SubSurface can't distinguish between
parent widgets and embedded widgets. The 7-byte header makes this
trivial.

## Widget Syntax

```
SubSurface[ app("fonzie") ]
SubSurface[ app(Var[bind("target_app")]) fallback(Label[ text("Loading...")]) ]
```

## Files to Modify

| File | Change |
|------|--------|
| `masque/src/masqued/session/surface.c` | Handle SubSurface embedding (session_id for embedded) |
| `facades/veneer/widget.c` | Add `w_surface()` for SubSurface |
| `facades/veneer/main.c` | Handle embedded app sessions |
| `masque/spec/Widgets.d/W0036-SubSurface.spec` | Widget definition |

---

# Addendum: Sasquatch Integration (Phase 6)

> Status: To be considered
> Source: `sasquatch.md`
> Depends on: Phase 1 (session_id), Phase 3 (inter-app comms)

## Overview

sasquatch is the remote server tier. It shares the wire protocol
with masqued. The 7-byte header works identically for sasquatch
because sasquatch is just another broker — same protocol, different
deployment model.

## How sasquatch Uses Session Routing

```
Remote Facade ←→ QUIC ←→ sasquatch ←→ Worker
                  ↓
          [session_id][surface_id][payload]
```

sasquatch routes messages by session_id + surface_id, just like
masqued. The wire format is identical. Workers are separate binaries
that speak the same protocol.

## Multi-User Sessions

sasquatch handles many concurrent sessions. The session_id in the
header enables:
- Session isolation (different users, different sessions)
- Worker routing (which worker handles which session)
- State management (per-session state in Redis/PostgreSQL)
- Hot reload (swap worker without dropping sessions)

## Scaling Path

```
v0.1: Single sasquatch, multiple workers (same machine)
    → Heavy mode, round-robin routing, SQLite state

v0.2: Single sasquatch, multiple workers (cross-machine)
    → QUIC internal IPC, Redis state, latency-aware routing

v0.3: Multiple sasquatch instances (clustered)
    → Load balancing across sasquatch instances

v0.4: Geographic distribution
    → Edge sasquatch instances, content delivery
```

## Files to Modify

| File | Change |
|------|--------|
| `masque/src/sasquatch/front_end.c` | Route by session_id + surface_id |
| `masque/src/sasquatch/session.c` | Parse 7-byte header |
| `masque/src/sasquatch/relay.c` | Handle new header in relay |

---

# Addendum: Wire Format Summary

> Status: To be considered
> Consolidates all phases into a single reference

## Complete Header Format

```
[type:u8] [session_id:u32] [surface_id:u16] [payload...]
```

7 bytes header. Used by ALL components:
- masqued (broker)
- bind library (app-facing)
- face library (facade-facing)
- sasquatch (remote server)
- Dexterity (relay — sees QUIC packets, not wire format)

## Message Categories

### Session-level messages (surface_id=0)
- MSG_HELLO, MSG_QUIT, MSG_SHUTDOWN
- MSG_OK_GET_READY, MSG_ERROR, MSG_FACE_CRASHED
- MSG_FACE_HELLO, MSG_INIT
- MSG_LAST_SURFACE, MSG_SURFACE_GONE
- MSG_RECONNECT

### Surface-level messages (surface_id>0)
- MSG_REGISTER, MSG_OK_SURFACE
- MSG_NEW_SURFACE, MSG_CLOSE_SURFACE, MSG_CLOSE_ACK
- MSG_FACE_READY, MSG_FACE_SIGNAL, MSG_FACE_VAR
- MSG_FACE_VAR_SET, MSG_FACE_SIGNAL_SEND, MSG_CONFIG

### Cross-app messages (session_id identifies target)
- MSG_CROSSAPP_CONNECT, MSG_CROSSAPP_VAR_GET
- MSG_CROSSAPP_VAR_SET, MSG_CROSSAPP_SIGNAL

## Key Design Principle

**Explicit routing, implicit connection.** The wire header carries
full routing context (session_id + surface_id). Connections are just
transport — they don't define identity or routing. This enables:
- Shared face processes (multiple sessions per face)
- Cross-app messaging (different sessions)
- Remote transport (routing over QUIC, SSH, WebSocket)
- SubSurface embedding (mixed sessions in one window)
- sasquatch integration (same protocol, different deployment)

## Implementation Phases

| Phase | What | Depends on |
|-------|------|-----------|
| 1 | Wire protocol restructure (7-byte header) | — |
| 2 | Surface close lifecycle (CLOSING state) | Phase 1 |
| 3 | Inter-app communication (4 opcodes) | Phase 1 |
| 4 | Remote transport (QUIC, relay, Dexterity) | Phase 1 |
| 5 | SubSurface widget (embedded sessions) | Phase 1, 3 |
| 6 | Sasquatch integration (multi-user) | Phase 1, 3 |

Each phase builds on Phase 1. Phase 1 is the foundation.

---

# Addendum: Meta-Tools and Protocol Observability (Phase 7)

> Status: To be considered
> Source: Design discussion on debuggability, replay, agents, shared sessions
> Depends on: Phase 1 (session_id on wire)

## Why Previous GUI Meta-Tools Failed

| Attempt | Problem |
|---------|---------|
| X11 protocol | Too low-level (pixels, events), no semantic structure |
| VNC/RDP | Pixel stream, no understanding of widgets or state |
| HTML DOM inspection | JavaScript-dependent, browser-specific, fragile |
| Apple Accessibility | Platform-specific, limited query model |
| Accessibility APIs | Read-only, no injection, no replay |
| Squid terminal recording | Byte stream, no semantic replay |
| Selenium/Playwright | Browser-specific, brittle selectors |
| AI agent frameworks | Too high-level (natural language), too low-level (DOM) |

## What Masque's Semantic Protocol Enables

Masque messages are NOT pixels, NOT DOM nodes, NOT natural language.
They are **semantic**:

- "counter increased by 1" (var update)
- "user clicked OK" (signal)
- "window title is Groucho" (var set)
- "close this surface" (lifecycle)

This means tools can UNDERSTAND the GUI, not just observe it.

| Capability | What it means |
|------------|--------------|
| Traceable | Every message has session, surface, sequence number |
| Categorizable | Type byte encodes message category |
| Filterable | Flags for priority, source, intent |
| Recordable | Timestamped log format captures full session |
| Replayable | Deterministic replay of recorded sessions |
| Observable | Agents can watch, query, and inject |

## Wire Protocol Extensions for Meta-Tools

### Header extensions (Phase 7)

```
[type:u8][session_id:u32][surface_id:u16][flags:u8][seq:u32][payload...]
```

12 bytes. Adds:
- **flags** (uint8): per-message options (priority, ack, recorded, injected)
- **seq** (uint32): monotonically increasing sequence number

The seq number enables:
- **Replay**: "replay messages 1000-2000"
- **Causality**: "what happened after this event?"
- **Shared sessions**: "sync to sequence 5000"
- **Debugging**: "where did the state diverge?"

### Flags byte

```
0x01: priority      — real-time signal vs batch update
0x02: ack-required  — receiver must acknowledge
0x04: recorded      — message is from a replay, not live
0x08: injected      — message is from an agent, not a user
0x10-0x80: reserved
```

Flags make the protocol observable by design. An agent can tag its
messages as "injected". A recorder can tag messages as "recorded".
A debugger can filter by flag.

### Message categories (type byte encoding)

```
0x00-0x0F: System      (HELLO, QUIT, SHUTDOWN)
0x10-0x1F: Lifecycle   (REGISTER, READY, CLOSE)
0x20-0x2F: State       (VAR, VAR_SET, VAR_GET)
0x30-0x3F: Intent      (SIGNAL, SIGNAL_SEND)
0x40-0x4F: Cross-app   (CONNECT, VAR_GET, VAR_SET, SIGNAL)
0x50-0x5F: Admin       (CMD_*, STATE_*)
0x60-0x6F: Observability (SNAPSHOT, RECORD, REPLAY, INJECT)
0x70-0x7F: Reserved
0x80-0xFF: App-specific (sub-types)
```

An agent can filter: "show me all signals from session 3" — just look
at type bytes 0x30-0x3F.

### State snapshots

New message type: `MSG_SNAPSHOT`

```
App → masqued: MSG_SNAPSHOT (request state dump)
masqued → App: MSG_SNAPSHOT (all vars, all surfaces, all sessions)
```

Enables:
- **Debugging**: "what's the current state?"
- **Migration**: "snapshot state, move to new machine, restore"
- **Shared sessions**: "sync to this snapshot"
- **Agent context**: "agent connects, gets current state, starts helping"

### Recording format

A recording is a sequence of messages with timestamps:

```
[timestamp:u64][seq:u32][type:u8][session:u32][surface:u16][flags:u8][payload...]
```

This is NOT the wire format. This is the recording format.
The wire format stays lean. The recording format adds metadata.

Replay is deterministic: feed the same messages in the same order,
get the same result.

### Command injection (agents)

Agents need to send signals and set vars, just like a user.
The bind library already supports this:
```c
masque_bind_send_signal_string(b, "clicked", "ok");
masque_bind_send_var_string(b, "counter", "42");
```

But agents also need:
- **Query current state**: MSG_SNAPSHOT
- **Observe changes**: filter by type category, watch specific vars
- **Inject events**: send signals with `injected` flag set
- **Conditional logic**: "if counter > 10, click reset"

### Shared sessions

Two users view the same session. One user makes changes, the other
sees them in real-time. This requires:
- Session state is accessible (MSG_SNAPSHOT)
- Messages are routed to multiple viewers
- One viewer is "active" (can inject), others are "observers"

### Migration

Move a session from screen A to screen B:
1. Snapshot state on A (MSG_SNAPSHOT)
2. Restore on B (MSG_RESTORE)
3. Hand off the session (MSG_RECONNECT)
4. A disconnects, B takes over

This is already in proxy.md (session handoff). The wire protocol
supports it because sessions are identified by session_id, not
by connection.

## Files to Modify

| File | Change |
|------|--------|
| `masque/src/com/wire.h` | Add flags, seq, SNAPSHOT/RECORD/REPLAY opcodes |
| `masque/src/masqued/masqued.c` | Sequence number generation, snapshot handling |
| `masque/src/masqued/session/session.c` | Snapshot state collection |
| `masque/src/bind/bind.h` | Add snapshot/replay API |
| `masque/src/bind/bind_recv.c` | Handle snapshot/replay messages |

## Key Design Principle

**The wire protocol should be designed for TOOLS, not just for apps.**

Every message should be:
1. **Traceable** — sequence number, session, surface
2. **Categorizable** — type encodes category
3. **Filterable** — flags for priority, source, intent
4. **Recordable** — timestamped log format
5. **Replayable** — deterministic, injectable
6. **Observable** — agents can watch, query, and inject

This is what Masque's semantic protocol enables that X11, VNC, DOM,
and accessibility APIs never could. The messages mean something.
Tools can understand them. Agents can drive them. Recorders can
capture them. Migrators can move them.

## Implementation Phases (Updated)

| Phase | What | Depends on |
|-------|------|-----------|
| 1 | Wire protocol restructure (7-byte header) | — |
| 2 | Surface close lifecycle (CLOSING state) | Phase 1 |
| 3 | Inter-app communication (4 opcodes) | Phase 1 |
| 4 | Remote transport (QUIC, relay, Dexterity) | Phase 1 |
| 5 | SubSurface widget (embedded sessions) | Phase 1, 3 |
| 6 | Sasquatch integration (multi-user) | Phase 1, 3 |
| 7 | Meta-tools and protocol observability | Phase 1 |

---

# Addendum: The 8th Byte — Header Extension Options

> Status: To be considered
> Source: Design discussion on header size, type field, sub-states
> Depends on: Phase 1 (header design)

## The Question

The proposed 7-byte header is:
```
[type:u8][session_id:u32][surface_id:u16][payload...]
```

If we go to 8 bytes, what does the extra byte buy us? Three models
have been discussed.

## Model A: 8 Flags (bitfield)

```
[type:u8][session_id:u32][surface_id:u16][flags:u8][payload...]
```

The flags byte is a bitfield — 8 independent boolean flags:

```
76543210
││││││││
│││││││└─ priority     (0=normal, 1=high)
││││││└── ack-required (receiver must acknowledge)
││││└──── compressed   (payload is compressed)
│││└───── fragmented   (part of a larger message)
││└────── recorded     (message is from replay)
│└─────── injected     (message is from an agent)
└──────── reserved
```

### Pros
- Every message carries its own metadata
- Agents can tag messages as "injected"
- Recorders can tag messages as "recorded"
- Debuggers can filter by flag
- No extra round-trips for metadata

### Cons
- QUIC already handles most transport concerns (priority, fragmentation)
- Flags accumulate complexity — each message type interprets differently
- Only 8 flags — runs out eventually
- Most flags are only relevant for specific use cases

### Verdict
Useful but QUIC already handles priority and fragmentation. The
"recorded" and "injected" flags are valuable for meta-tools. Worth
doing if we're already adding the byte.

## Model B: 255 App-Specific Opcodes

```
[type:u8][session_id:u32][surface_id:u16][app_op:u8][payload...]
```

The type byte has a special value (0xFF = "extended opcode"). When
type=0xFF, the next byte (app_op) is the real opcode:

```
type=0x00-0xFE: system opcodes (masque protocol)
type=0xFF:      app-op mode → app_op byte defines the message
```

Third-party apps define their own opcodes without touching wire.h:

```
App A sends: [0xFF][session=1][surface=3][app_op=42][payload...]
App B sends: [0xFF][session=2][surface=1][app_op=1][payload...]
```

### Pros
- Extensible without modifying wire.h
- Third-party apps get their own opcode space
- Inter-app comms becomes just another set of app-opcodes
- Clean separation: system opcodes (0x00-0xFE) vs app opcodes (0xFF+app_op)

### Cons
- Two-level indirection (type → app_op) adds parsing complexity
- Only 255 app-opcodes per type byte (but 255 is plenty)
- App-opcodes are invisible to system tools (filtering harder)
- Breaking change if app-opcodes conflict with future system opcodes

### Verdict
Interesting for extensibility but over-engineered. Inter-app comms
already has system opcodes (80-83). Third-party extensibility can
wait until we have real use cases.

## Model C: Sub-States per Opcode

```
[type:u8][session_id:u32][surface_id:u16][sub:u8][payload...]
```

Each opcode family has up to 256 sub-states. The type byte identifies
the family, the sub byte identifies the variant:

```
MSG_CLOSE_SURFACE(32) sub=0: REQUEST     — close this surface
MSG_CLOSE_SURFACE(32) sub=1: ACK         — close confirmed
MSG_CLOSE_SURFACE(32) sub=2: LAST        — last surface in session
MSG_CLOSE_SURFACE(32) sub=3: GONE        — all surfaces gone, exit

MSG_CROSSAPP(80) sub=0: CONNECT         — initial handshake
MSG_CROSSAPP(80) sub=1: VAR_GET         — read var from other app
MSG_CROSSAPP(80) sub=2: VAR_SET         — write var to other app
MSG_CROSSAPP(80) sub=3: SIGNAL          — send signal to other app

MSG_FACE_VAR(23) sub=0: SET             — update var
MSG_FACE_VAR(23) sub=1: GET             — query var
MSG_FACE_VAR(23) sub=2: DELETE          — remove var
MSG_FACE_VAR(23) sub=3: LIST            — list all vars
```

### Pros
- Collapses related messages into families (4 CLOSE_SURFACE variants
  become 1 opcode + 4 sub-states)
- Reduces opcode sprawl (we're at 50, growing fast)
- 256 variants per family — "never think about it again"
- Sub-state is semantically meaningful (close/ack/last/gone)
- Easy to filter: "all CLOSE_SURFACE messages" = type=32

### Cons
- All messages in a family share the same type byte (filtering is coarser)
- Sub-state interpretation depends on the opcode (each family defines its own)
- More complex parser (two levels of dispatch)
- Sub-state 0 convention needed (what does sub=0 mean for each opcode?)

### Verdict
Most powerful. Reduces opcode sprawl, makes related messages obvious,
and 256 variants per family is more than enough. The sub-state byte
is the most useful single byte we could add.

## Analysis: Which Model Wins?

### Current opcode growth

```
Current: 50 opcodes (system + admin)
Phase 1: +0 (restructure, no new opcodes)
Phase 2: +2 (MSG_LAST_SURFACE, MSG_SURFACE_GONE)
Phase 3: +4 (MSG_CROSSAPP_*)
Phase 4: +0 (transport, no new opcodes)
Phase 5: +0 (SubSurface, uses existing)
Phase 6: +0 (sasquatch, reuses masque opcodes)
Phase 7: +3 (MSG_SNAPSHOT, MSG_RECORD, MSG_REPLAY)

Total: ~59 opcodes after all phases
```

59 opcodes fits in uint8 (256 max). But the growth won't stop.
Each new feature adds 2-4 opcodes. In 2 years we could be at 100+.

### Model C solves the growth problem

With sub-states, CLOSE_SURFACE is 1 opcode + 4 sub-states instead
of 4 opcodes. Cross-app is 1 opcode + 4 sub-states instead of 4
opcodes. That's 7 fewer opcodes, and the pattern scales: any new
variant just needs a new sub-state, not a new opcode.

### Recommended: Model C + Flags from Model A

```
[type:u8][session_id:u32][surface_id:u16][sub:u8][payload...]
```

8 bytes. Clean. Every field is power-of-2 aligned:
- type: 1 byte (256 opcodes × 256 sub-states = 65K combinations)
- session_id: 4 bytes (4 billion sessions)
- surface_id: 2 bytes (65K surfaces per session)
- sub: 1 byte (256 variants per opcode family)

Total: 8 bytes. The "tidy" number. And the flags from Model A can
be encoded in the sub byte's high bits if needed later:

```
sub byte: [flags:4][sub_type:4]
  flags: priority, ack, recorded, injected
  sub_type: 16 variants per opcode family
```

This gives us 16 sub-states (enough for most families) AND 4 flags
in a single byte. Future-proof without over-engineering.

## Revised Header Format

If we go with 8 bytes:

```
[type:u8][session_id:u32][surface_id:u16][sub:u8][payload...]
```

Where `sub` encodes:
- Bits 7-4: flags (priority, ack, recorded, injected)
- Bits 3-0: sub-state (0-15 variants per opcode family)

This is the recommended path. It's clean, extensible, and
"never think about it again" for both opcode growth and per-message
metadata.
