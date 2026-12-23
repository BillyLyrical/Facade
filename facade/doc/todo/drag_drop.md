# Drag and Drop — Discrete Drops Across Distance

> Status: PROPOSAL — design sketch, not a work plan. Spec changes need
> approval; wire opcode allocation is Committee-owned. Do not implement
> from this doc.
> Date: 2026-12-23
> Related: `../vision.md` (discrete events only, text > binary),
> `../wire.md` (opcode allocation), `new_widgets.md` (TreeTable defers
> DnD to v2), `../doc/writing_facades.md` (per-face style systems)

## The question

Can Facade drag-n-drop between surfaces, sessions, faces, hosts?
Short answer: yes — because the vision already splits drag into the
two halves DnD needs.

## Core decomposition (vision-compliant)

`../vision.md`: *"Discrete events only (silent motion). Continuous
interactions, drag deltas, … are processed locally by the renderer and
never cross the wire."*

DnD decomposes cleanly along that line:

| Half | What | Where it lives |
|---|---|---|
| Continuous | motion, hover feedback, drag image | local to each face, pointer tracked in-process while the button is down |
| Discrete | `DRAG_START`, `DRAG_END`, `DROP` | the wire — state changes and completed actions, exactly the pipe's currency |

No motion delta ever crosses. Each candidate window renders drop
feedback from its **own** local pointer tracking; it only needs to be
told *that a drag is active and what it carries* — a discrete state
change, broadcast once at start and once at end.

## Distance matrix

### 1. Same surface (one window) — no wire at all

The face handles native drag internally (GTK and WebKit both ship DnD
toolkits). The completed drop is an ordinary signal with a string
payload — the same mechanism as a button click. **Needs only spec
conventions, zero wire changes.**

### 2. Same host, across sessions / faces — broker-mediated drag state

Source face publishes `DRAG_START(payload_ref)` → broker fans it out
to candidate surfaces (same fan-out shape as vars) → each target face
tracks the pointer locally and shows feedback → on drop, target sends
a discrete signal; payload routes app↔app or via broker.

The broker already knows every surface on the host — it is the natural
matchmaker for "who might accept this drag?"

### 3. Cross-host — QUIC peer relay

The peer mesh (`peer.c`) already carries discrete messages host-to-
host; `DRAG_START/DROP` relay over it the same way vars do.

**The caveat is physical, not protocol:** a pointer only crosses hosts
if pointer-sharing (Synergy-style) exists — it does not today. Realistic
cross-host UX is either:

- (a) pointer sharing ships someday, and DnD rides along, or
- (b) "pick up on A, put down on B" — a clipboard-like intermediate,
  still just discrete messages.

Do not build (a)'s prerequisite as part of DnD.

## Payload rule

Vision: text > binary. A drop carries a **reference**, never a blob:

- a file path, a row id, a URL, selected text
- large data is handed off by reference and resolved by the
  receiver's app — never streamed across the wire

Fail safe: a face that mishandles a drag must die alone. The broker
treats a bogus `DRAG_START` like any other bad message — same rule
as a malformed signal.

## Spec surface (needs approval)

Modest by design — two properties, one signal convention:

| Item | Kind | Meaning |
|---|---|---|
| `draggable` | property (source) | widget may be dragged; payload derived from the widget's existing content (text, target_url, …) unless a payload property is later added |
| `droppable` | property (target) | widget accepts drops; face shows drop feedback |
| `ondrop` | signal (target → app) | completed drop, payload string |

No `drag_enter`/`drag_leave` signals: enter/leave feedback is
face-local (continuous half). The app hears only the completed action.

## Wire extension (Committee-owned)

Three messages — `DRAG_START`, `DRAG_END`, `DROP` — as a new command
in the drag-state class. Allocation note: `../wire.md` says 0xE0–0xFE
are private/unowned and **standard components ERROR on them**, so this
opcode must be explicitly allocated by the Committee, not picked from
the private range.

Routing options (open):

1. **Broker-mediated** — drag state is session-scoped state the broker
   already brokers; matches "broker is a matchmaker."
2. **Direct face↔face** post-handoff — lower latency, but face↔face
   messaging does not exist today; would be a new channel.

Recommendation: broker-mediated. Consistent with how vars/signals
already fan out; direct face↔face is a separate architectural question
that DnD should not smuggle in.

## Phases

1. **Same-surface DnD** — spec conventions only (`draggable`,
   `droppable`, `ondrop`); native DnD inside one face; drop = signal.
   No wire change. Unblocks TreeTable row reordering and theme
   editing (`texturize.md`'s "drag and drop into themes").
2. **Cross-session, same host** — `DRAG_START/END` broadcast +
   broker fan-out. Spec unchanged.
3. **Cross-host** — peer relay of the same discrete messages. Gated
   on peer mesh maturity and an explicit UX decision (pointer sharing
   or pick-up/put-down). Not before.

## Non-goals

- Motion deltas, drag images, or hover state on the wire — ever.
- Binary payloads — references only.
- Native X11 XDND as the mechanism: GTK↔WebKit could drag between
  windows today with zero new protocol, but it is X11-only, invisible
  to the broker (the app never learns of the drop), and dead on any
  other display server. Rejected — portable and debuggable beats free.
- Pointer sharing — prerequisite for the *nice* cross-host UX, not a
  part of this proposal.

## Open questions (Committee)

- Opcode allocation for the drag-state messages.
- Payload reference resolution: does the target's app resolve a path
  itself, or does the broker mediate (permissions, sandboxing)?
- Multi-target drags (one source, several droppable siblings) —
  first cut: only the final `DROP` target is named.
- TreeTable v2 (`new_widgets.md`) defers row DnD — phase 1 should
  land its conventions first so TreeTable inherits them.
