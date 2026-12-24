# Multiplexing Multi-User / Split-Seat Traffic — Broker vs. App vs. Face

> Status: **Partially implemented** — attach API + write-wheel shipped; observer
> var fan-out is the next architecture piece. See "Architecture vs policy"
> before treating any "settled" line below as a community decision.
> Date: 2026-08 (architectural discussion)
> Builds on: `vision.md`, `wire.md`, `facaded.md`, `facade_ctl.md`, `network.md`, `todo/next.md`

---

## The architectural question

Multi-user / split-seat usage asks where traffic for a single surface should be
multiplexed: **Broker (`facaded`)**, **App (`libfacade-bind`)**, or **Face
(`libfacade-face`)**?

Earlier multi-user sharing assumed routing traffic through `facaded` as an
option, not a hard architectural requirement. Because Facade owns the spec and
all three libraries, every node can technically multiplex control and data —
and each sits at a different trust and state boundary. This document maps the
current attach mechanisms (`GIVEN`, `TAKE`, `OBSERVE`, `REPLACE`), identifies
gaps in the current implementation, and compares multiplexing at all three
nodes.

---

## Current state: `GIVEN`, `TAKE`, `OBSERVE`, `REPLACE`

Today a surface has a single seat (`surf->face_handle`) that bundles three
concerns: **presentation** (receiving `NEW_SURFACE` and `VAR_SET`),
**control** (emitting `FACE_VAR` / `FACE_SIGNAL`), and **window lifecycle**
(`FACE_READY`, `CMD_CLOSE`, `CMD_REOPEN_RESULT`).

| Concept | Role | Implementation |
|---|---|---|
| **`REPLACE`** | Cutover SM (`RUNNING → REPLACING → RUNNING`), **not** an attach mode. Shared by hot-reload, admin `CMD_SWITCH_FACE`, crash recovery, `TAKE`, and `RELEASE`. | `src/broker/lifecycle/surface_sm.c:315,331-338`, `src/broker/lifecycle/replace.c:43-165` |
| **`TAKE`** (`1`) | Exclusive seat steal: saves `prev_face_type` once, arms `REPLACE` with `external_pending=1` (no spawn, hides old face), waits up to 10s for caller `FACE_HELLO`, hands app's direct channel (`OK_SURFACE`) to caller. | `src/broker/session/face_handlers.c:511-557`, `src/broker/lifecycle/replace.c:63-68` |
| **`GIVEN`** (`2`) | Intended for a pre-armed / already `WAITING_FACE` surface (hello only). | `src/broker/session/face_handlers.c:492-509` |
| **`OBSERVE`** (`3`) | Read-only multi-viewer list (`observer_handles[8]`). Snapshots `NEW_SURFACE` and fans out `NEW_SURFACE`, `CMD_CONFIG`, `CMD_HIDE_SURFACE`, `CMD_CLOSE`/`CMD_CLOSE_ACK`, plus `CMD_VAR_SET`/`CMD_SIGNAL_SEND` (gated-mirror). Never touches `external_handle` or `REPLACE`. | `src/broker/session/face_handlers.c:426-468,587-599`, `src/broker/session/session.c:110-172`, `src/broker/session/surface.c:193,200-212,268` |

### Why split-seat is blocked today

1. **Fused seat (`TAKE` hides the window):** Only one peer can receive
   `OK_SURFACE` and drive the App, so handing control to `facade-ctl` or an
   agent hides the human's visible GUI face.
   *Mitigated by wheel-first:* the human keeps the visible seat; the agent
   observes + `WHEEL_TAKE`.
2. **Direct local data plane bypasses `facaded`:** After `OK_SURFACE`, local
   App ↔ Face `VAR_SET` / `SIGNAL_SEND` / `FACE_VAR` / `FACE_SIGNAL` travel over
   a private UDS. Observers no longer go blind — gated-mirror + snapshot
   deliver live vars on the FACE socket (A1–A6, case11) — but the seat display
   path is still direct by design.
   (By contrast, remote `peer_role == 1/2` already routes `VAR_SET` /
   `FACE_VAR` through `facaded`.)

### Concrete gaps in the current attach implementation

Items 1–4 were fixed in this session (regression-tested in `test/ctl`
case6/case7). Items 5–6 remain open.

1. **[FIXED] Observer write-guard hole:** `facaded_handle_face_ready()` rejects
   non-seat handles (`face_handlers.c:296-302`), but `facaded_handle_face_close()`
   (`face_handlers.c:317-331`) and `facaded_handle_reopen_result()`
   (`session.c:592-611`) used to ignore `handle` (`(void)handle;`). A read-only
   `OBSERVE` handle could close or force-close someone else's surface.
   Fix: shared `surface_handle_is_seat()` in `session.c`; both close paths
   now refuse non-seat handles. Test: `test/ctl/observe_close.c` (case7).
2. **[FIXED] Pre-hello `TAKE` disconnect / timeout spawned wrong face:**
   `FACE_ATTACH(TAKE)` overwrites `surf->face_type` with the caller's
   `face_type` (`face_handlers.c:543-544`). If the caller disconnected or hit
   the 10s `FACE_ATTACH_HELLO_TIMEOUT_SEC` deadline before `FACE_HELLO`,
   `attach_drop_external()` (`face_handlers.c:76-80`) and
   `facaded_attach_timeouts()` (`face_handlers.c:673-681`) re-fired `REPLACE`
   with `external_pending=0`, spawning `surf->face_type` (e.g. `facade-ctl`)
   instead of restoring `prev_face_type`.
   Fix: `attach_cancel_pending()` restores `face_type` from `prev_face_type`
   and clears the external-attach state — **only** on the still-pending
   (pre-hello) path. Post-hello crash deliberately still respawns the current
   `face_type` (`facade-ctl`); only `FACE_RELEASE` restores `prev_face`
   (`facade_ctl.md:275`). Test: `test/ctl/mid_replace_take.c --mode
   arm-disconnect` (case6).
3. **[FIXED] `GIVEN` was a stub:** `facaded_handle_face_attach()`
   (`face_handlers.c:492-509`) replied `OK` if `WAITING_FACE`/`REPLACING`, but
   never recorded `external_handle`, so `FACE_RELEASE` later denied it.
   Fix: `GIVEN` now sets `surf->external_handle = handle` (hello-only
   reservation + later release recognition) without `external_pending`
   (no 10s timeout), without `REPLACE`, without saving `prev_face_type` —
   the surface was already spawned/pre-armed for this client.
4. **[FIXED] `CMD_SWITCH_FACE` ignored `external_handle`:**
   `session_switch_face()` (`src/broker/session/face_swap.c:52-69`) could swap
   a surface while an external seat held it, leaving stale external attach
   state. Fix: skip surfaces with `external_handle >= 0`.
5. **[FIXED] Single-surface attach scalars:** `libfacade-face` stored one scalar
   `f->observing` flag (`src/face/face.c:190`), and `facade-ctl` stored one
   global `(g_session, g_surface)` pair, even though a regular face connection
   serves many `(session, surface)` pairs. Observing surface A then surface B
   clobbered A's state — release hit only B, A's observe was leaked.
   Fix: `libfacade-face` keys attach state by `(session, surface, mode)` in
   `attaches[]` (`face_internal.h`); `FACE_READY` is swallowed only when the
   *message's* pair is an `OBSERVE` attach. `facade-ctl` keeps a
   `g_targets[]` of `{session, surface, mode, wheel}`; `release`/`wheel`/
   `set`/`signal`/`tree` take optional `session`/`surface` (default = most
   recent target) and `state` lists all targets. `face_ensure_connected`
   means a second observe no longer tears down an existing conn.
   Also fixed while here: broker `FACE_VAR`/`FACE_SIGNAL` forwarding now
   targets the header's `(session, surface)` and checks `wheel_handle` on
   *that* surface (one handle may hold wheels on several). Test: `test/ctl`
   case10 (two sessions, one conn, release A leaves B attached).
6. **[A7 SHIPPED] Peer-cred / auth plug on `FACE_ATTACH` and `WHEEL_TAKE`:**
   Identity (pid/uid/gid) is captured and a single `face_auth_action()`
   consults `ops.face_action_allowed` (or local-trust allow if unset).
   Case12 proves both entries run. The *policy* (who may observe / wheel)
   is **B1/B2 UNRATIFIED** — do not treat local trust as a community
   decision.

---

## Structural asymmetry across the three libraries

The three libraries do not start from the same information today:

- **Broker (`facaded`)** owns the **lifecycle, surface SM, blueprint pipeline
  (`parse → macro → validate → i18n → emit`), stylesheet resolution, and
  identity/auth boundary** (`SO_PEERCRED`, peer PSK, admin allowlist). It
  originates `NEW_SURFACE`, `CONFIG`, `REPLACE`, `HIDE`, `CLOSE`. It stays out
  of the local data path by default (`vision.md` §3: *"The broker is a
  matchmaker, not a relay"*), but already mediates `VAR_SET`/`FACE_VAR` on the
  QUIC peer path (`peer_role == 1/2`).
- **App (`libfacade-bind`)** owns the **authoritative per-surface `var_cache`
  and `bind_var_cache_replay`** (`src/bind/bind.c:187-242`), updates the cache
  on every `VAR_SET` and `FACE_VAR` (`src/bind/bind_recv.c:69-73`), and
  serializes incoming `FACE_VAR`/`FACE_SIGNAL` onto the App's single event
  loop. Today each `bind_surface_t` holds only one `face_conn`
  (`src/bind/bind.c:161`).
- **Face (`libfacade-face`)** is the only node that receives **both** the
  emitted tree (`NEW_SURFACE`) and live direct `VAR_SET` / `SIGNAL_SEND`
  today, and already parses var bindings (`src/face/face_tree.c`) and fans out
  `VAR_SET` per session (`src/face/face_cmd.c:108-128`).

Because `NEW_SURFACE` originates in Broker while `var_cache` already lives in
`libfacade-bind`, no single node has every artifact of a multi-renderer
surface today.

---

## Comparing the three mux sites

### 1. Multiplex at the Broker (`facaded`)

**Topology:** Every viewer/controller connects to `facaded` over its normal
`FACE` socket (e.g., via `OBSERVE` or a split-seat attach mode). When
broker-mediated mode is active on a surface, `facaded` sits in the data plane
just as it already does for `peer_role == 1/2`: fanning out `VAR_SET` /
`SIGNAL_SEND` to all attached faces (primary + observers) and accepting
authorized `FACE_VAR` / `FACE_SIGNAL` from writers.

**Best-fit use cases:**
- **Cross-user / cross-host sharing & untrusted peers:** remote helper over
  QUIC or `ssh -X`, shared multi-user workstation where user B observes or
  assists user A, or admin inspection (`groucho`, `facade-ctl`). Participants
  never touch each other's raw UDS; `facaded` enforces auth and policy at one
  choke point.
- **Central policy & audit:** rate limiting, per-app traffic throttling
  (`todo/next.md:51`), audit/journal capture (`todo/journal.md`), and
  uniform cross-peer routing.
- **Transparent face crash/replace:** Broker already owns the surface SM and
  `REPLACE`, so observers/followers stay attached across renderer changes.

**Tradeoffs & blind spots:**
- **Puts `facaded` on the hot path:** breaks Vision #3 (*"matchmaker, not a
  relay"*) whenever active, adding one IPC hop to the primary user's updates
  too (and requiring either broker mediation from session start or a clean
  mid-session handoff if toggled dynamically).
- **Duplicate var-state cache:** Broker would need its own var snapshot cache
  for late-joining observers, duplicating what `libfacade-bind` already
  maintains.

---

### 2. Multiplex at the App (`libfacade-bind`)

**Topology:** Each `bind_surface_t` holds a small set of `face_conn` slots
instead of one. Broker remains the matchmaker/auth plane (delivering
`NEW_SURFACE` to each Face and notifying `libfacade-bind` of secondary Face
URIs/capabilities). `libfacade-bind` replays its existing `var_cache` to each
newly connected Face and fans out `VAR_SET` / `SIGNAL_SEND` directly to all of
them; incoming `FACE_VAR` / `FACE_SIGNAL` from writers serialize naturally on
the App's single event loop.

Two complementary layers live here:
- **Transport mux in `libfacade-bind`:** N direct App↔Face connections per
  surface, zero broker data-plane relay, reusing `bind_var_cache_replay`
  verbatim (which also eliminates the Phase 4 `TAKE`/`REPLACE` missing-var gap
  for free).
- **App-level domain multi-user policy:** Apps that need domain-aware rules
  (e.g., "only Bob may edit while a save is running", "show presenter banner",
  conflict resolution) receive writes directly at the source of truth.

**Best-fit use cases:**
- **Light Services ("one app process, many users/surfaces", `todo/next.md:90`):**
  One app process serving multiple users/devices directly with O(N) App↔Face
  streams and zero broker data bottleneck.
- **Multi-device & co-pilot driving:** Same surface visible on laptop
  (`veneer`), phone (`flintlock`), and driven by an agent (`facade-ctl`), with
  authoritative write ordering at the App.
- **Preserving Vision #3 at scale:** Broker handles only setup, auth, and
  tree delivery; high-rate discrete var streams (timers, meters, live plots)
  stay off the broker loop.

**Tradeoffs & blind spots:**
- **Broker cannot observe live var traffic** without a separate tap/mode.
- **Auth must remain broker-issued:** Broker must authorize each participant
  and issue scoped connection authority/capabilities so the App doesn't have
  to re-implement OS-user / PSK / admin policy.
- **Library coupling:** Apps must link the updated `libfacade-bind`.

---

### 3. Multiplex at the Face (`libfacade-face`)

**Topology:** The primary Face already holds both halves of a live surface:
`NEW_SURFACE` / `CONFIG` / `HIDE` / `CLOSE` from Broker, and live `VAR_SET` /
`SIGNAL_SEND` directly from App over its `app_srv` connection. A local mux in
`libfacade-face` can expose live tree + var streams to local secondary
clients and relay authorized `FACE_VAR` / `FACE_SIGNAL` writes back to App.

**Best-fit use cases:**
- **Local split-seat on a single desktop:** Human uses `veneer` while local
  `facade-ctl` co-pilots or inspects the same window — zero broker hop, zero
  App changes, primary latency untouched.
- **Window-scoped companions:** Accessibility (`a11y`) readers, screen/capture
  helpers, or overlay tools that want the exact rendered tree and live vars of
  one window instance.

**Tradeoffs & blind spots:**
- **Scoped to the Face's lifetime:** Drops if the Face crashes, reloads, or
  gets `TAKE`/`REPLACE`'d.
- **Local-only:** Does not solve cross-machine / remote multi-user usage on
  its own.
- **Auth boundary:** Needs Broker-issued local capability tokens (or UDS
  peer-cred checks) so every Face doesn't re-implement authorization policy;
  also requires all participating Faces to link the mux-capable
  `libfacade-face`.

---

## Side-by-side comparison

| Dimension | **Broker (`facaded`)** | **App (`libfacade-bind`)** | **Face (`libfacade-face`)** |
|---|---|---|---|
| **What gets muxed** | Tree, vars, signals, lifecycle | Vars, signals, `var_cache` replay (N `face_conn`s) | Tree + live vars/signals from one seat |
| **Vision #3 (matchmaker, not relay)** | Off when active | **Preserved** | **Preserved** |
| **Primary-user hop latency** | +1 IPC hop through broker | **Direct (0 extra hops)** | **Direct (0 extra hops)** |
| **Late-join var snapshot** | Broker needs a new var cache | **Built-in** (`bind_var_cache_replay`) | Partial (only bound/raw vars seen so far) |
| **Trust / auth boundary** | **Native** (`SO_PEERCRED`, PSK, admin policy) | Needs broker-introduced capability/token | Needs broker-issued token or local-only trust |
| **Survives Face crash / swap** | **Yes** | **Yes** (`OK_SURFACE` + `var_cache` replay) | No (tied to Face lifetime) |
| **Cross-host / QUIC ready** | **Yes** (already built for `peer_role`) | **Yes** (once `face_conn` uses `facade_transport_t`) | Local only |
| **Primary sweet spot** | Cross-user/remote sharing, admin/audit, untrusted peers | Light Services, multi-device, co-driving with authoritative ordering | Local split-seat & window companions (`a11y`, local agent) |

---

## Synthesis: layered control plane + deliberate data-plane choice

The three mux sites are **not mutually exclusive** — they map directly to
three distinct architectural boundaries:

1. **Broker = Security, Auth, and Lifecycle/Tree Plane (always):**
   Broker owns identity, authorization (`OBSERVE` vs. `CONTROL` vs. `TAKE`),
   surface lifecycle, and blueprint emission (`NEW_SURFACE`). Regardless of
   where live vars are multiplexed, every participant gets its tree and
   permissions through Broker.
2. **App = State & Domain-Authority Plane:**
   Best data-plane fan-out when the App is a shared service serving multiple
   renderers/users and authoritative write ordering + `var_cache` replay matter
   most.
3. **Face = Local Presentation Plane:**
   Best local tap when a single rendered window needs zero-latency local
   companions (`a11y`, capture, local `facade-ctl`) without waking Broker or
   modifying Apps.
4. **Broker-relayed data plane = Opt-in Policy (useful, not required):**
   Best when participants cross an OS-user or network trust boundary, or when
   Broker itself must inspect/throttle/audit live var traffic.

### Direct handoff default, broker-proxying as opt-in *(A1 demo topology; B5 general policy)*

Data-path routing between App and Face is a **policy choice, not an
architectural requirement** to proxy through `facaded`:

- **Default (local UDS): direct App ↔ Face handoff.** Keeps `facaded` out of
  the hot path (`vision.md` §3), preserves zero-hop latency for solo and
  local multi-user surfaces, and lets `libfacade-bind` / `libfacade-face` handle
  direct fan-out (`var_cache` replay, local co-pilot/a11y).
- **Opt-in: broker-mediated proxying.** `facaded` proxying live data traffic
  remains a supported policy option whenever its choke point is genuinely
  needed — cross-user / untrusted `OBSERVE`, broker-level audit or traffic
  throttling (`todo/next.md:51`), or isolating participants from the App's
  direct UDS (this is also the shipped default on broker↔broker QUIC
  `peer_role == 1/2` in `network.md:476`, where direct handoff is noted as an
  opt-in future optimization).

### Split-seat authority semantics (orthogonal to mux location)

Wherever multiplexing lives, the role/authority model should separate
**presentation** from **write control** and **lifecycle**:

- **Viewer (`OBSERVE`):** receives tree + initial var snapshot + live
  `VAR_SET`/`SIGNAL_SEND`; strictly read-only (including broker-enforced
  rejection of `CLOSE` / `REOPEN_RESULT`).
- **Writer / Control (split-seat):**
  - *Co-pilot (concurrent drive):* **non-goal** — no design, no wire bytes.
    *(Policy B3, not architecture. See "Architecture vs policy".)*
  - *Exclusive write-wheel + live GUI viewer:* plumbing **shipped** (A4);
    exclusivity is **policy B3**.
- **Seat steal (`TAKE`):** retained only when actually replacing the renderer
   or running headless.

#### Exclusive write-wheel + live GUI viewer *(A4 plumbing; B3 exclusivity policy)*

Co-pilot (concurrent human + agent writes with authoritative ordering) is a
**non-goal**. Split-seat is: the agent/helper holds the write wheel while the
human's visible GUI stays open and live; releasing returns control to the GUI
with zero window blink or respawn.

```
App (bind) ──VAR_SET/SIGNAL_SEND──→ seat's face_conn (human GUI, live)
    ▲
    └──FACE_VAR/FACE_SIGNAL── facaded ──←── agent (wheel holder, FACE socket)
```

- **Display push unchanged:** the seat never loses its App connection, so the
  GUI stays live and handoff is zero-blink in both directions.
- **Agent writes are broker-mediated:** the wheel holder sends
  `FACE_VAR`/`FACE_SIGNAL` on its FACE socket; facaded delivers on that
  surface's bind socket. `bind_recv.c:187-191` already accepts this path (the
  remote-face delivery), so the App side needs nothing. What's new is the
  broker forwarding writes from the wheel holder.
- **Agent drop auto-returns the wheel** to the display seat. No respawn, no
  `REPLACE`.
- **Tree for the driver:** the agent composes `OBSERVE` + wheel. `OBSERVE`
  stays the tree/lifecycle channel (no new tree path).
- **Human clicks still reach the App** (the seat's direct conn is untouched) —
  last-write-wins, not designed co-pilot. Suppressing human input is App-side
  gating later, if ever needed.

#### Wire semantics (pinned)

Wheel is a separate capability from `OBSERVE` — composed, not welded. Same
small-header family as the attach API (`src/com/wire.h`):

| Cmd | Byte | Payload | Reply |
|---|---|---|---|
| `CMD_WHEEL_TAKE` | `0x2B` | `[u32 session][u8 surface]` | `[u8 status][u32 session][u8 surface]` |
| `CMD_WHEEL_RELEASE` | `0x2C` | `[u32 session][u8 surface]` | `[u8 status][u32 session][u8 surface]` |

Status reuses `FACE_ATTACH_OK` / `DENIED` / `NO_SESSION` / `BUSY` /
`UNSUPPORTED`.

Broker rules:

- `WHEEL_TAKE` requires the caller to already hold an `OBSERVE` attach on that
  surface (a blind writer is useless). One delegated writer per surface — a
  second `WHEEL_TAKE` gets `BUSY`.
- Default wheel holder is the seat (`wheel_handle = -1`). `WHEEL_TAKE` records
  `wheel_handle`; `WHEEL_RELEASE` clears it.
- While a wheel is held, the broker forwards that handle's `FACE_VAR` /
  `FACE_SIGNAL` to the surface's bind socket. Writes from other observer
  handles are ignored (same write-guard as `CLOSE` / `REOPEN_RESULT`).
- The seat's own direct writes on its `face_conn` are **not** gated in v1.
- `WHEEL_TAKE` / `WHEEL_RELEASE` never touch the seat: no `REPLACE`, no
  `HIDE`, no spawn, no `prev_face_type`. The wheel survives `TAKE` and
  `FACE_RELEASE` — it is orthogonal to the seat.
- Wheel holder disconnect without release → `wheel_handle` cleared (wheel
  returns to the seat). Nothing else happens.
- `FACE_RELEASE` of the `OBSERVE` attach while holding the wheel clears the
  wheel first (implicit release).

#### Mouse pointer

The pointer stays the human's. The agent has no virtual pointer and does not
move the OS cursor — it writes vars, and the window re-renders from the App's
`VAR_SET`. The human's pointer is still over their window; hover and clicks
still reach the App (above). "Agent is driving" feedback (a bound status var,
a title-bar badge) and pointer/input suppression are later affordances, not
wheel mechanics.

---

## Architecture vs policy — what must be right vs what needs committee

This document mixes two kinds of claims. Collapsing them is how a local
technical preference becomes an accidental social contract.

**A. Critical architecture (demo gate).** Technical invariants of the
plumbing. If these are wrong, the demo is wrong or the core is unmaintainable.
We decide these by argument and implement them now. They must leave clean
plug-points for policy, not hard-code it.

**B. Important policy (committee / community negotiation).** Product, trust,
and multi-user rules. A single engineer's local view is not sufficient title.
Do **not** mark these RESOLVED in this doc without broader buy-in. Architecture
must not depend on which way they go.

### A. Critical architecture (get right before the demo)

| # | Invariant | Why it is architecture |
|---|---|---|
| A1 | **Topology:** seat keeps the direct App↔face UDS (zero-blink display). Observers receive vars only via **broker fan-out on their existing FACE socket**. No second `face_conn` to the App for observers. | Data-path shape. Choosing differently later means reconnect cutover. |
| A2 | **Read-only is structural.** The observer path has no write pipe to the App. Non-wheel `FACE_VAR` is refused at the broker (already). We never hand observers an App UDS. | Auth boundary lives at the broker. A direct observer→App pipe would bypass it silently. |
| A3 | **Single var authority.** `var_cache` lives only in `libfacade-bind`. Broker does **not** cache var values. Late-join snapshot = bind replays its cache when told an observer attached; broker forwards to *that* observer only. | Two caches split-brain. Bind is already the authority (`bind.c:187-242`). |
| A4 | **Delegated writes stay broker-mediated.** Wheel holder's `FACE_VAR`/`FACE_SIGNAL` is delivered to the bind socket (shipped). Seat's direct writes unchanged. | The wheel gate only works if writes cannot detour around it. |
| A5 | **Wire shape is not new.** Broker→observer uses `CMD_VAR_SET` / `CMD_SIGNAL_SEND` (what `face_cmd.c` already consumes on the FACE channel). Mirror source is bind's existing `CMD_FACE_VAR` / `CMD_FACE_SIGNAL` on the bind socket (the remote-face path). Snapshot is a burst of the same. No new var payload contract. | Wire-contract invariance — policy-free. Do not invent a second var encoding. |
| A6 | **Lifecycle.** Observe attach → snapshot; live updates while attached; release stops delivery; surface close tears down the observer list. | Matches existing tree fan-out (`surface_observer_fanout`). |
| A7 | **Auth plug points, not auth policy.** Identity is consulted only at `FACE_ATTACH` / `WHEEL_TAKE` entry. The *check* is B1/B2. | Lets us ship demo plumbing under local trust without pretending we settled who may watch/drive. |

### B. Important policy (committee — do not unilaterally "settle")

| # | Question | Notes |
|---|---|---|
| B1 | **Who may `OBSERVE`** — peer-cred, allowlist, cross-user? | **UNRATIFIED.** Plug is `ops.face_action_allowed` (`action="observe"`); default local trust. |
| B2 | **Who may `WHEEL_TAKE`** — same-user only? roles? human approval? | **UNRATIFIED.** Same plug (`action="wheel"`). Wheel plumbing exists; the *right* is undecided. |
| B3 | **Co-pilot vs exclusive wheel.** We built exclusive wheel and called co-pilot a non-goal. That is a **product call**, not a physics fact. | Community may want concurrent drive, priority, or time-share. Do not encode "co-pilot is impossible" in the core. |
| B4 | **Multi-human driving** — take turns on the wheel, or something richer? | Related to B3. |
| B5 | **Default data path beyond local same-user** — direct vs broker-proxy. | "Direct default" is fine for the demo topology; as a *global* default it is policy (`network.md` already has a different shipped default on QUIC). |
| B6 | **Capability tokens** vs local UDS trust. | Not needed for wheel-first plumbing; needed if anyone gets a non-broker data path (B5). |
| B7 | **Audit / throttle / log** of var and observe traffic. | `todo/next.md:51`. |
| B8 | **Input suppression** — may the wheel suppress human clicks? | Currently pointer stays human's (product). |
| B9 | **Remote / multi-host attach** rules. | Depends on B1/B2/B5. |

### How prior "settled" lines map

| This doc says | Actually |
|---|---|
| Direct handoff default, broker-proxy opt-in | **A1** for the seat display path (demo topology). **B5** as a general policy. |
| Wire contract invariance | **A5** — architectural, policy-free. |
| Capability tokens not needed for wheel-first | **A6/A7** scope: correct *because* all delegated writes go through the broker (A4). Becomes **B6** the moment that stops being true. |
| Co-pilot non-goal; exclusive write-wheel | **B3** (policy). The *plumbing* for one delegated writer is **A4** (shipped). |
| Mouse pointer stays the human's | **B8** (policy / product affordance). |
| Path is per-role at attach time | **A1** for the roles we ship. **B5** for how roles are granted. |

**Demo-gate reading.** If the demo is local, same-user, human-GUI + agent
split-seat: ship **A1–A7**. Leave **B1/B2** as local trust with the A7 plug
points in place. Do not block the demo on committee, and do not let the demo
text claim B3–B9 are community-settled.

**Implemented (this cut).** A1–A6 observer var fan-out: gated-mirror (broker
tells bind when observers go 0↔N), late-join snapshot via `CMD_BIND_SNAPSHOT` +
n×`FACE_VAR` to one dest only, live `VAR_SET`/`SIGNAL_SEND` fan-out. Regression:
`test/ctl` case11. **A7 plug points shipped:** `face_auth_action()` consulted
only at `FACE_ATTACH` and `WHEEL_TAKE` entry; peer cred (pid/uid/gid) captured
via `ipc_server_get_peer_cred`; default is local trust (missing
`ops.face_action_allowed` = allow — UDS file mode is the trust boundary).
Regression: `test/ctl` case12. **B1/B2 still unratified** — ratify policy in
the hook body, not by scattering checks.

---

## Open design decisions

These are tracked here for history. Classification (architecture vs policy)
is authoritative in the section above — a "RESOLVED" label means we have a
working technical answer, not that the community has ratified it.

1. **Broker policy & wire-path mechanics:** **A1/A5 — path is per-role, chosen
   at attach time.** Wheel-first pins the split-seat path: display push stays
   direct on the seat's `face_conn`, agent writes go broker-mediated (FACE
   socket → bind socket). The broker does not select a path per session for v1
   — the role determines it. Generalization beyond local same-user is **B5**.

2. **Wire contract invariance:** **A5 — yes, already invariant.**
   Face→App is `CMD_FACE_VAR` / `CMD_FACE_SIGNAL` regardless of which socket
   carries it (direct `face_conn` or broker-delivered on the bind socket);
   App→Face is `CMD_VAR_SET` / `CMD_SIGNAL_SEND`. The broker translates at the
   boundary (`peer.c:502`). Wheel writes reuse the exact payload shape
   `dispatch_var` already parses (`name_len:u16 name type:u8 val`) — no new
   wire contract, only new commands.

3. **Capability-token handoff:** **A4-scoped — not needed while every
   delegated write crosses the broker.** Tokens become **B6** the moment a
   participant gets a non-broker data path (App-muxed or Face-muxed co-driving,
   cross-user direct handoff). Not "rejected" — just not needed for this
   plumbing.

4. **Split-seat write model:** **B3 (policy) with A4 plumbing shipped.**
   We implemented exclusive write-wheel (`CMD_WHEEL_TAKE` `0x2B` /
   `CMD_WHEEL_RELEASE` `0x2C`, broker `wheel_handle` + `FACE_VAR`/`FACE_SIGNAL`
   forwarding). Treating co-pilot as a non-goal is a **product policy** call
   (B3), not an architectural impossibility — do not freeze it into the core.

5. **Current attach API cleanup (prerequisite):**
   Regardless of the chosen mux site, the existing bugs/gaps in
   `face_handlers.c` / `session.c` apply immediately to today's single-seat
   attach API. **Status:** the four broker-side bugs (observer write-guard,
   TAKE pre-hello restore, GIVEN seat record, SWITCH_FACE external skip) and
   the multi-surface attach-state scalars are **fixed** (see "Concrete gaps"
   above). Still open: the actual `FACE_ATTACH` / `WHEEL_TAKE *policy* (**B1**/**B2**).
   A7 plug points are shipped (case12); default is local trust.

6. **Observer var fan-out:** **A1–A6 shipped.** Gated-mirror +
   `CMD_BIND_OBSERVERS` / `CMD_BIND_SNAPSHOT`; late-join snapshot to one dest;
   live `VAR_SET`/`SIGNAL_SEND` fan-out. Regression: `test/ctl` case11.
   Read-only is structural (A2). Who may observe is still **B1** (A7 plug).
