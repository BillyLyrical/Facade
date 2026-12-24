# facade-ctl — Session inspector & controller

> Status: **Implemented + live success criteria passed** (2026-12-14)
>   Attach API (`wire.h` 0x28–0x2A) + libfacade-face helpers + binary
>   `faces/facade-ctl/` → `~/bin/facade-ctl`. Suite attach tests still open.
> Date: 2026-08-11 (moved `todo/` → `doc/` after v0.9 live run)
> Builds on: session face stickiness, capture path, admin allowlist, face SM
> Sibling: `facade_acme.md` (LLM-built UIs — different seat)
> Enables: headless GUI tests, LLM app driving, later a11y tree dumps, multi-viewer
> Related: `network.md`, `todo/dexterity.md` (remote / multi-peer)

## The idea

A CLI that lets an agent (or script) **read and drive Facade sessions**
without a mouse — xdotool’s job, but semantic (widgets, vars, signals)
instead of pixels and keycodes.

**It is not an app.** It does not replace countdown/synth logic.
It takes the **face seat** (renderer/controller peer) on sessions it is
given, so it can hold the real widget tree and emit the same signals a
button would.

```
app (countdown) ──tree──► facade-ctl (face) ◄── CLI ── LLM / test / human script
        ▲                       │
        └──── signals / vars ───┘
```

## Roles (do not merge with facade-acme)

| | **facade-ctl** | **facade-acme** |
|---|---|---|
| Seat | Face | Bind (app) |
| Job | Inspect / drive sessions we don’t “own” as logic | Host LLM-authored blueprints as a real app |
| Tree | Wire-faithful (`on_widget` / `on_prop`) | Registers bp text; sees its own app callbacks |
| Who picks Face | ctl *is* the face when attached | User/visage picks veneer/flintlock/etc. |

## Security model — Option B (own-and-drive + observe)

**Default: no admin. No writes into sessions ctl does not hold.**

| Mode | May do | May not do |
|---|---|---|
| **Own / given** | Full tree, set vars, send signals, capture, close | — |
| **Observe** | sessions list; live tree only after multi-viewer (v1.5) | set / signal / steal seat |
| **`--admin` (opt-in)** | Legacy bind admin extras if ever needed; **not** required for take | Implicit admin on every run |

**Rationale:** universal inject (old “option A”) is xdotool with extra
steps and no auth. Face sockets today have no peer-cred; until remote
auth lands (`../doc/network.md`), ctl must not be a global write
key. Admin stays a flag, never the default identity. **Take/release go
through the face attach API** (same trust as being spawned as a face),
not bind `CMD_SWITCH_FACE`.

**Attach policy:** one face per surface (current rule). To drive a live
user session: explicit take via the **face attach API** (below), not bind
admin. Observe mode never steals the window.

## Attach API (option B) — implemented (wire + broker)

Pure face-socket control plane so ctl never links `libfacade-bind`.
Session remains the auth boundary (`facaded.md`); surface remains the
seat owner. Opcodes assigned in `wire.h`: **0x28–0x2A** (face range).

**Var fan-out:** observers get live `VAR_SET`/`SIGNAL_SEND` via broker
gated-mirror + late-join snapshot (`mux.md` A1–A6, `test/ctl` case11).
Tree/lifecycle multi-viewer is implemented.
**Attach integration tests** (take → set/signal → release) are in `test/ctl/`.

### Why FACE, not BIND

| Need | Today | B |
|------|--------|---|
| List sessions | bind admin `STATE_SESSIONS` | `FACE_SESSIONS` on FACE socket |
| Become seat | facaded `posix_spawn` or groucho `CMD_SWITCH_FACE` | `FACE_ATTACH` then existing `FACE_HELLO` |
| Hand seat back | disconnect → crash respawn of *same* face type | `FACE_RELEASE` → REPLACE to saved previous face |

### Roles / modes (v1 of B)

| Mode | Value | Meaning |
|------|-------|---------|
| `TAKE` | 1 | Replace current writer; arm REPLACE; **no spawn** — caller FACE_HELLOs |
| `GIVEN` | 2 | Surface already `WAITING_FACE` for this client (spawned or pre-armed); hello only. Records `external_handle` so `FACE_RELEASE` later recognizes the caller; no SM change, no timeout. |
| `OBSERVE` | 3 | Multi-viewer read-only: tree/lifecycle fan-out, never steals the seat. Write-shaped commands (`FACE_READY` ok-ack path aside, `CLOSE`, `REOPEN_RESULT`) are ignored for observer handles. |

Split-seat **write-wheel** (`CMD_WHEEL_TAKE` `0x2B` / `CMD_WHEEL_RELEASE`
`0x2C`) is a separate capability composed with `OBSERVE` — not an attach
mode. Agent observes the tree, holds the wheel, writes go broker-mediated
while the human's GUI stays the live display seat. Semantics pinned in
`mux.md` ("Split-seat authority semantics" → "Wire semantics").

Policy for v1: FACE socket peer is local (UDS). `TAKE` allowed for any
connected face client (same trust as being spawned). Remote/PSK later
gates the same mode byte. Bind `--admin` is **not** required.

**OBSERVE (implemented):** per-surface observer list (max 8). On attach,
broker may snapshot `NEW_SURFACE`; subsequent tree emits, HIDE, CLOSE fan
out to observers. `FACE_READY` from non-seat handles is ignored, and so are
`FACE_CLOSE` / `CMD_REOPEN_RESULT` — only the seat may close or force-close
a surface (`surface_handle_is_seat()` in `session.c`). Release
detaches only (no REPLACE). Live vars fan out to observers via broker
gated-mirror (`mux.md` A1–A6).

### Messages (wire sketch)

Header uses the usual 4-byte small header. Replies reuse the **same cmd
byte** as the request (STATE_* pattern), payload starts with `u8 status`
(0=ok, else error code) unless noted.

#### `CMD_FACE_SESSIONS` (0x28 — implemented)

- **Request:** face → broker, empty payload  
- **Reply:** broker → face  

```
[u8 status=0]
[u16 count]
repeat count:
  [u32 session_id]
  [str app_name]
  [str app_identity]
  [u8 surface_count]
  repeat surface_count:
    [u8 surface_id]
    [str face_type]          /* "" if none */
    [u8 sm_state]            /* surface_sm state enum */
    [u8 active]
    [str title]              /* declared Window[title(...)] from REGISTER */
    [str bp_name]            /* blueprint name; "" when loaded as text */
```

Mirrors bind `STATE_SESSIONS` plus per-surface seat info a face client
actually needs. Parse helper can live in libfacade-face.

#### `CMD_FACE_ATTACH` (0x29 — implemented)

- **Request:** face → broker  

```
[u8 mode]                   /* TAKE | GIVEN | OBSERVE */
[u32 session_id]            /* also in header; payload repeats for clarity */
[u8 surface_id]             /* 0 = first / only running surface of session */
[str face_type]             /* caller identity: "facade-ctl" or path basename */
```

- **Reply:** broker → face  

```
[u8 status]                 /* 0 ok, 1 denied, 2 no session, 3 busy, 4 unsupported, … */
[u8 surface_id]             /* seat granted for this surface */
[u32 session_id]
```

**Broker effect of `TAKE` (status 0):**

1. Resolve session + target surface; must be `RUNNING` (or already waiting for us).  
2. Save `prev_face_type` on the surface if not already mid-swap (release target).  
3. Set `switch_face_type = face_type` from request; `replace_reason = REASON_FACE_SWAP`.  
4. `sm_run(SURFACE_EV_REPLACE)` — `lifecycle_effects_begin_replace` takes the
   **external hello** path when `external_pending`: hide old face, arm
   `REPLACING`, **do not** `facade_spawn_face`.  
5. Reply status 0. Client then sends existing **FACE_HELLO** + listen URI.  
6. Existing path: `FACE_HELLO` → tree → `FACE_READY` → `OK_SURFACE` to app with ctl’s URI.

Pending external hello times out after **10s** (`FACE_ATTACH_HELLO_TIMEOUT_SEC`)
into REPLACE spawn of the current `face_type` (same class as crash recovery).
If the caller disconnects or times out **before** `FACE_HELLO` (still-pending
case), the broker **cancels** the attach: `attach_cancel_pending()`
restores `face_type` from `prev_face_type` and spawns the previous face.
The same restore applies after a successful `FACE_HELLO` — a dead taker
has no session to resume, so a drop (quit or crash) gives the human their
face back and a new agent re-`TAKE`s (see rules table below). Only a clean
`FACE_RELEASE` is a hand-back without a respawn gap.

**`GIVEN`:** no SM change if already `WAITING_FACE`; reply 0 and let hello
proceed. The broker records `surf->external_handle = handle` so the later
`FACE_HELLO` reserves the seat for this caller and `FACE_RELEASE` is
recognized — but does **not** set `external_pending` (no 10s timeout), fire
`REPLACE`, or save `prev_face_type`. The surface was already spawned/pre-armed
for this client.

**`OBSERVE`:** status 0 + observer bookkeeping; tree snapshot when one
exists. Multi-viewer second-handle fan-out is live (v1.5). Observer handles
are write-guarded: `FACE_CLOSE` and `CMD_REOPEN_RESULT` are ignored.

**Face type matching:** after attach, `surf->face_type` is the caller’s
`face_type` string so later `face_find` / stickiness / release target
that name. Register `facade-ctl` in the faces table (or pass a path) so
release can spawn the previous renderer.

#### `CMD_FACE_RELEASE` (0x2A — implemented)

- **Request:** face → broker  

```
[u32 session_id]
[u8 surface_id]
```

- **Reply:** status + ids (same shape as ATTACH reply)

**Broker effect:** only if this FACE handle is the seat for that surface.
Clear external-attach flag; set `switch_face_type = prev_face_type`
(or registry default); `REPLACE` with **normal spawn** path. Client may disconnect after reply (or after HIDE/GONE).
App receives `OK_SURFACE` with the restored face URI.

Disconnect without RELEASE: crash path, not a clean hand-back. The broker
restores `prev_face_type` and respawns it (the human's face comes back);
a new agent re-`TAKE`s. This applies both before and after `FACE_HELLO` —
a dead taker has no session to resume. (Older behavior respawned the
taker's `face_type`, i.e. `facade-ctl`, which is a control CLI and never
`FACE_HELLO`s — the surface stuck in `REPLACING`. Fixed.)

#### `CMD_WHEEL_TAKE` / `CMD_WHEEL_RELEASE` (0x2B / 0x2C — implemented)

Split-seat write-wheel, composed with `OBSERVE` (not an attach mode).
Semantics pinned in `mux.md` ("Split-seat authority semantics").

- **Request:** face → broker

```
[u32 session_id]
[u8 surface_id]
```

- **Reply:** status + ids (same shape as ATTACH reply)

**Broker effect:** `WHEEL_TAKE` requires the caller to already hold an
`OBSERVE` attach on the surface (a blind writer is useless); one delegated
writer per surface — a second `WHEEL_TAKE` gets `BUSY`. The holder's
`FACE_VAR` / `FACE_SIGNAL` are delivered on the surface's **bind** socket
(where `bind_recv` already dispatches them — same path as remote-face
delivery). The seat is never touched: no `REPLACE`, no `HIDE`, no spawn, no
`prev_face_type`. `WHEEL_RELEASE` (or disconnect of the holder) clears the
wheel — it auto-returns to the seat. `FACE_RELEASE` of the `OBSERVE` attach
implicitly drops a held wheel first.

### Sequence (take → drive → release)

```
ctl                                facaded                         app
 │  FACE_SESSIONS                   │                               │
 │ ────────────────────────────────►│  list sessions/surfaces       │
 │  ◄────────────────────────────────                               │
 │  FACE_ATTACH(TAKE, sid, "facade-ctl")                            │
 │ ────────────────────────────────►│  save prev; arm REPLACING;
 │  ◄────────────────────────────────  no spawn; OK
 │  FACE_HELLO(listen)              │                               │
 │ ────────────────────────────────►│  tree NEW_SURFACE             │
 │  on_widget / on_prop / on_done   │                               │
 │  FACE_READY                      │                               │
 │ ────────────────────────────────►│  OK_SURFACE(ctl uri) ─────────►│
 │                                  │                               │ app ↔ ctl direct
 │  send_var / send_signal          │◄──────────────────────────────│
 │  FACE_RELEASE                    │  REPLACE → spawn prev face    │
 │ ────────────────────────────────►│  OK_SURFACE(prev uri) ────────►│
 │  disconnect                      │                               │
```

### libfacade-face API (implemented)

```c
/* Discover — before or without being seat */
int facade_face_query_sessions(facade_face_conn_t *f, facade_face_sessions_t *out);

/* Attach / release — before facade_face_hello when TAKE */
int facade_face_attach(facade_face_conn_t *f, uint8_t mode,
                       uint32_t session_id, uint8_t surface_id,
                       const char *face_type,
                       uint8_t *out_surface_id, uint32_t *out_session_id);
int facade_face_release(facade_face_conn_t *f,
                        uint32_t session_id, uint8_t surface_id,
                        uint8_t *out_surface_id, uint32_t *out_session_id);

/* Return: >=0 FACE_ATTACH_* status (0=ok); <0 FACADE_FACE_ERR_*.
 * Synchronous wait helpers (drain until same-cmd reply, 3s timeout).
 * Modes: FACADE_FACE_ATTACH_TAKE / GIVEN / OBSERVE. */
```

Keep transport-agnostic: same functions over `unix://` or later `quic://`.

### Mapping to ctl commands

| ctl JSON cmd | Attach API |
|--------------|------------|
| `sessions` | `FACE_SESSIONS` |
| `take <session>` | `FACE_ATTACH(TAKE)` + `FACE_HELLO` + `wait tree` |
| `observe <session>` | `FACE_ATTACH(OBSERVE)` + `wait tree` (no hello) |
| `wheel` | `WHEEL_TAKE` (requires `observe` first) — drive without taking the seat |
| `wheel-release` | `WHEEL_RELEASE` — wheel returns to the seat, stay observing |
| `release` | `FACE_RELEASE` (seat REPLACE or observer detach) |

**Multi-surface targets:** one FACE connection serves many
`(session, surface)` pairs. `take`/`observe` record a target;
`release`/`wheel`/`wheel-release`/`set`/`signal`/`tree` accept optional
`session`/`surface` and default to the **most recent** target.
`state` lists all targets with their mode and wheel flag.
`FACE_READY` is swallowed only when that pair's attach is `OBSERVE` — a
seat attach on another pair proceeds normally.
| `tree` / `set` / `signal` | existing face callbacks + `send_*` (set/signal seat only) |
| `quit` | disconnect (clean if released; else broker recovery) |

Observe-only `tree` without take: `observe` then `tree`.

### Implementation order (when approved)

1. [x] `wire.h`: assign 0x28–0x2A; face range comment + status/mode macros  
2. [x] Broker: face_handlers dispatch + external-attach arm in replace path  
3. [x] `libfacade-face`: send/reply parse + public helpers  
4. [x] `faces/facade-ctl/`: CLI + tree dump + take/release  
5. [x] Live: take countdown → set/signal → release → veneer back  
   (`test/lifecycle` still 20/20 after broker attach)
6. [ ] Automated suite tests (5 cases below) in `test/`

### Non-goals of B (this draft)

- Co-drive (two writers)
- Bind `--admin` or `STATE_SESSIONS` for ctl
- QUIC / mTLS (same messages later)
- ~~Live var fan-out to observers~~ — later shipped via gated-mirror (`mux.md` A1–A6)

### Coordination with V4 three-body (do not regress)

Past bind/broker/face shutdown races were fixed by one surface SM, one
teardown funnel (`lifecycle/teardown.c` + `surface_sm.c`), reasons on the
wire, and **swap ≠ crash** (`lifecycle/About.md`). ATTACH/RELEASE must not grow a
second lifecycle.

| Rule | Meaning |
|------|---------|
| **Arm only** | `FACE_ATTACH` / `FACE_RELEASE` only `sm_run(REPLACE)` (+ hide / `OK_SURFACE`). They are not close, not ready, not QUIT. |
| **App/bind never see new opcodes** | Bind still only gets `OK_SURFACE` / closed / vars — same as `CMD_SWITCH_FACE` today. |
| **External seat = normal face path** | After arm: existing `FACE_HELLO` → `NEW_SURFACE` → `FACE_READY` → app `OK_SURFACE`. No parallel ready/close rules for ctl. |
| **Disconnect ≠ release** | Clean hand-back is explicit `FACE_RELEASE`. Socket drop is `FACE_DISCONNECT` (crash recovery). Order: reply RELEASE → face gets HIDE/GONE → ctl disconnects. |
| **Crash restores `prev_face_type`** | A dead taker has no session to resume: drop (pre- or post-hello) restores `prev_face_type` and spawns it — the human's face comes back, a new agent re-`TAKE`s. Never use `switch_face_type` for crash (`lifecycle/About.md`). `facade-ctl` is a control CLI, not a spawnable face — respawning it leaves the surface in `REPLACING`. |
| **One in-flight replace per surface** | Second ATTACH/RELEASE while pending → status busy. Pre-hello disconnect/timeout cancels the pending attach (restores `prev_face_type`); post-hello drop is `FACE_DISCONNECT` recovery (same class as `on_die` during spawn). |
| **No bind-side attach state** | Teaching bind “attach” recreates three-body confusion. Forbidden. |
| **External `face_pid`** | Prefer UDS peer pid on FACE connect; never `SIGTERM` pid 0. `ref_count` / one entry per face type unchanged. |

**Tests (keep `test/lifecycle` 20/20; attach suite is `test/ctl/test_ctl.py`):**

1. take → set/signal → release → previous face back, app never restarts  
2. take → app QUIT mid-take (replace in progress)  
3. take → ctl SIGKILL without release → prev face restored, app survives  
4. release → user X on restored veneer (three-body close still green)  
5. double TAKE → second gets busy  
6. take → disconnect before `FACE_HELLO` → `prev_face_type` restored, `facade-ctl` never spawned  
7. observe → `CMD_CLOSE` ignored (read-only seat guard), seat and app survive

## Transport / remote

v0.9 is **local only** (`unix://` to facaded). Same wire protocol as
any peer — later `--connect quic://…` is a URI change, not a rewrite.
facaded remains the routing/auth daemon for peers; ctl is a normal peer,
not a special daemon. Peer QUIC is specified in `network.md` (broker↔broker; not yet built).

## v0.9 scope (C, libfacade-face + control channel)

### In

- **Language:** C99; binary `~/bin/facade-ctl`
- **In-tree:** `faces/facade-ctl/` (face seat) or `tools/facade-ctl/` —
  prefer **`faces/facade-ctl/`** so Makefile/plan.md match other faces
  if it links `libfacade-face`; CLI wrapper may live in same dir.
- **Control channel for LLM:** stdio JSON-lines on the CLI process that
  owns the face connection (see `facade_acme.md` for the shared command
  style). Unix socket optional later if a long-lived ctl is needed.
- **Commands (v0.9):**

  | Command | Meaning |
  |---------|---------|
  | `sessions` | `FACE_SESSIONS` dump (attach API, not bind) |
  | `tree [surface]` | Blueprint-shaped + live props from face callbacks |
  | `vars` / `var <name>` | Cached / bound values |
  | `set <var> <value>` | `facade_face_send_var_*` (own/given only) |
  | `signal <name> [payload]` | Same path as widget `onclick` (own/given only) |
  | `screenshot [path]` | Face capture when the seat supports it |
  | `take <session>` / `release` | `FACE_ATTACH(TAKE)` / `FACE_RELEASE` |
  | `wait` | blocking sink — `until` / `silence_ms` / `timeout_ms` / `tail` |
  | `quit` | Clean disconnect |

  **`wait`** blocks until a predicate, silence, or deadline (same shape as
  facade-acme; prefer it over polling `vars`):

  ```text
  wait {until:{var:"title", eq:"done"}, timeout_ms:30000}   → why=match
  wait {until:{signal:"go"}, timeout_ms:60000, tail:5}     → event + tail
  wait {until:{next:true}, silence_ms:30000}                → why=silence if idle
  wait {until:{surface:true}}                               → tree ready
  ```

  Reply: `why` ∈ `match` | `silence` | `deadline`, `match_kind`, `seq`
  (monotonic), `event` (the match), `tail[]` (last N events).

- **Output:** indented text (LLM-friendly) matching blueprint structure;
  optional `--json` later. Node addresses = **var names and signal names**
  (what apps already speak), not a parallel `@n1` scheme. Wire `node_id`
  may appear for debugging but is not the primary handle.
- **Non-goals v0.9:** multi-face on one session, multi-user co-drive,
  QUIC, focus/geometry a11y props, pixel click injection, Perl.

### Out (phased)

| Phase | Content |
|-------|---------|
| v1.0 | Stable `ui_tree` format shared with acme/a11y docs; diff-after-act |
| v1.5 | Read-only multi-viewer (second attach observe); focus/bounds props |
| v2. | Multi-driver + multi-host; identity beyond local pid; QUIC deploy |

## Relationship to remote architecture

Docs/todo already describe facaded as **routing + auth daemon** for
local and remote peers, brokers talking to each other, QUIC desired.
facade-ctl does not implement that; it **consumes** it later as a
standard client. Keep ctl’s CLI transport-agnostic (URI in, protocol out).

## Open decisions

1. Exact stdio framing (one JSON object per line vs length-prefixed) —
   match whatever facade-acme settles on so one shim serves both.
2. Screenshot in observe mode: only if capture can be authorized
   without giving write; may be own/given-only in v0.9.
3. Directory: `faces/facade-ctl/` vs `tools/facade-ctl/` at impl time.
4. Attach reply correlation: same-cmd status byte (draft) vs `CMD_OK`/`CMD_ERROR`
   with corr_id on expanded header (deferred).
5. External TAKE: one pending external attach per surface (queue/deny concurrent).

## Success criteria (v0.9) — live run 2026-12-14

- [x] List sessions via `FACE_SESSIONS` and print a readable tree after take
- [x] Own/given session: set var + fire signal; app logic reacts  
  (`start` → Counting, `stop` → Paused, `set count` reflected)
- [x] `take` + `release` restore previous face without app restart  
  (app pid unchanged; veneer respawned; transient multi-veneer is  
  existing `kill_deadline +20s` replace policy)
- [x] Refuses set/signal when not seat (no attach / after release)
- [x] No bind link, no admin flag in default help path
- [x] Works against countdown + veneer without code changes to those apps

Also verified live: concurrent second `take` → `busy`; same-process double  
`take` → `already seated`.

**Known UX of TAKE (by design):** while ctl holds the seat the window is  
**down** (headless face). Each `take`/`release` is a full FACE_SWAP  
(hide → ctl → spawn prev). Batch drive under one seat to minimize blinks.

**Future (not v0.9):** keep the visible window as **observer** while ctl  
holds a **write-only** wheel — same role split as multi-viewer / remote  
agent drive (`network.md`, `todo/dexterity.md`).  
OBSERVE multi-viewer + var fan-out + write-wheel are implemented
(`mux.md` A1–A6 / B3 policy).
