# Phase 5 — Thread-safety / re-entrancy / instance-safety

> Status: **Plan for discussion** (not implemented)  
> Date: 2026-12-15  
> Related: [`../PLAN.md`](../PLAN.md) Phase 5 · [`doc/abi.md`](../doc/abi.md) · [`src/broker/broker.h`](../src/broker/broker.h) · [`src/bind/plan.md`](../src/bind/plan.md) · [`src/face/plan.md`](../src/face/plan.md) · [`doc/face.md`](../doc/face.md) vs [`doc/writing_facades.md`](../doc/writing_facades.md)  
> Prior art (external, optional): pthread pools/channels article removed from `todo/` (`Go_Flavored_Concurrency_in_C.html`) — useful background only; **not** a Facade roadmap.

## Why this is open

PLAN Phase 5 still says: *harden vs document single-thread + instance-safety; minimal code only after decision.* Docs currently **disagree** with each other and with the code in places. Half-done locking is worse than a clear single-thread story (already a PLAN risk).

This plan freezes **contracts first**, then lists the **minimal work** that makes those contracts true. No Go-style runtime, no broker thread pool.

---

## 1. Systemic map — who runs where

```
                    ┌─────────────────────────────────────┐
  OS / transport    │  NNG recv thread(s)                 │
                    │  QUIC packet loop thread            │
                    │  (com/ only — not app logic)        │
                    └──────────────┬──────────────────────┘
                                   │ event pipe → main
          ┌────────────────────────┼────────────────────────┐
          ▼                        ▼                        ▼
   APP seat                   BROKER seat              FACE seat
   libfacade-bind             libfacade-broker         libfacade-face
   + app logic                + facaded/squiz host     + concrete face
   poll/drain thread          ONE poll thread          UI / poll thread
```

| Seat | Threads that touch seat state | Intended concurrency |
|------|-------------------------------|----------------------|
| **Broker** | Host main loop only (NNG/QUIC wake the fd; **no** broker logic on worker threads) | **Single-threaded pump** |
| **Bind** | App main (`poll`/`drain`); optional **other** threads may **send** | **Send-safe; callbacks on poll thread** |
| **Face lib** | Face main (poll/drain); optional send from workers | **Send-safe; callbacks on drain/UI thread** |
| **Concrete faces** | UI toolkit thread (GTK/FLTK/raylib) | **Single-threaded UI** |
| **com/ IPC** | Internal NNG/QUIC threads + event pipe | Isolated; bridges into seat loops |

**Non-goal:** thousands of cheap fibers/goroutines, cross-seat shared locks, multi-threaded `facade_broker_poll`.

---

## 2. Three contracts (freeze these)

### C1 — Thread-safety (multi-thread *API* use)

| Seat | Contract (proposed freeze) |
|------|----------------------------|
| **Broker** | **Not thread-safe.** One thread calls all `facade_broker_*` / host poll. Never concurrent. |
| **Bind** | **Instance-safe for send:** `facade_bind_send_*` / admin send may be called from **any thread**. **Poll/drain/registration** only from the thread that owns the handle (or under the documented recv path). |
| **Face lib** | Same shape as bind: **send** any thread; **poll/drain/callback registration** single owner thread. |
| **Faces / apps** | Default **single-threaded**. Multi-thread only if they obey seat contracts above. |

### C2 — Re-entrancy (calling *into* the library from a callback)

| Seat | Contract (proposed freeze) |
|------|----------------------------|
| **Broker** | **Not re-entrant.** No `facade_broker_*` from inside ops callbacks (except documented, if any — today: none). |
| **Bind** | **Allowed from callbacks:** send APIs (`send_*`, `close_surface`, …) while **not** holding `send_lock` across the callback. **Forbidden:** nested `facade_bind_poll` / `drain` on the same handle; registering callbacks from inside a callback unless explicitly documented. |
| **Face lib** | **Allowed:** send APIs from `on_*` callbacks (must not re-enter `facade_face_drain` / `poll`). **Forbidden:** nested drain; toolkit calls that re-enter face drain (idle-defer tree rebuild — already a veneer rule). |

**Rule of thumb:** *callbacks may produce outbound messages; they may not re-enter the receive pump.*

### C3 — Instance-safety (no hidden global seat state)

| Requirement | Today |
|-------------|--------|
| All seat state hangs off `facade_bind_t` / `facade_face_conn_t` / `facade_broker_t` | Largely true for bind/broker handles |
| No function-level statics that alias across instances | **Violations exist** (see §4) |
| Two binds / two face conns / squiz embed + tests coexist | Mostly OK if statics fixed |
| Logging session id | **Process-global** (`g_log_session`) — one process, one session tag; document or move onto handle |

**Deployment rule stays:** one **broker process** per user/host/socket — that is process topology, **not** a license for C statics inside the library.

---

## 3. Decision options (user call)

| Option | Meaning | Cost |
|--------|---------|------|
| **A. Document only** | Write C1–C3; fix **doc lies**; no code locks beyond what’s already there | Low — risk: docs still over-claim “thread-safe” |
| **B. Full harden** | Make bind+face fully safe for arbitrary multi-thread use of *all* APIs including poll | High — wrong for UI seats; easy to deadlock |
| **C. Contract + close gaps** (recommended) | Freeze C1–C3 per seat; **fix violations of the frozen contract**; align all docs; minimal tests | Medium — matches ABI “thread-safety is a new API in a new spec year if ever” spirit |

**Recommendation: C.**  
- Broker stays single-threaded (ABI + `broker.h` already say so).  
- Bind/face: keep send/recv locks; **prove** callback/re-entry rules; fix instance-safety holes.  
- Do **not** build pools/channels into facaded.

---

## 4. Known gaps (audit inventory)

### 4.1 Documentation contradictions (must fix under any option)

| Claim | Conflict |
|-------|----------|
| `doc/face.md`: face lib is **not** thread-safe | `writing_facades.md` + `faces/plan.md` + `face/plan.md`: **is** thread-safe (send/recv locks) |
| `writing_apps.md` / `writing_bindings.md`: bind “thread-safe” | Incomplete — no re-entrancy rules; easy to read as “poll from any thread” |
| `abi.md`: broker not thread-safe, not re-entrant, instance-based | Bind/face docs don’t mirror the same three-way split (thread / re-enter / instance) |
| `face/plan.md`: “faces single-threaded — no changes needed” | Fine for toolkit; doesn’t state **library** contract for future worker threads |

### 4.2 Re-entrancy (C2) — code vs docs

| Area | Observation | Risk |
|------|-------------|------|
| Bind `fire_surface_ready` | Explicitly **without** `send_lock` so app may send in callback | Good; must stay that way |
| Bind drain path | Callbacks during recv — if any path holds `recv_lock` across callback **and** callback calls a recv-lock API → deadlock | Audit: only allow send_* from callbacks; document |
| Face callbacks | Docs say callbacks fire **under `recv_lock`** and send is safe (recv → send order) | If callback calls something that takes **recv_lock** again → deadlock (registration APIs) |
| Nested `poll`/`drain` | Not guarded | Document **forbidden**; optional debug assert (`in_callback` / `in_drain` flag on handle) |
| Broker ops | ABI: not re-entrant | Keep; host must not call back into broker from hooks |

### 4.3 Instance-safety (C3) — concrete holes

| Location | Issue | Severity |
|----------|--------|----------|
| `face_tree.c` `static staged_tree_t g_staged` | Shared stage buffer across connections in one process | **High** if two `facade_face_conn_t` in one process (tests, multi-face embed) |
| `com/log.c` `static g_log_session` | Process-global session tag | **Medium** — document “one session per process” or store on caller-provided context |
| `i18n` `static char lang[128]` (filename helper) | Static return buffer | **Medium** — not re-entrant / not instance-safe |
| `parser.c` `static char errmsg[128]` | Static error string | **Medium** — same |
| Transport registry (`server_transports[]`) | Process-global registration | **Low** — init-once OK if never mutated after init; document |
| `nng_inited` static in ipc_server | Once-flag | **Low** — ensure thread-safe init or host-before-threads |

Bind handle fields and broker opaque handle: **OK** (state on instance).

### 4.4 Thread-safety (C1) — what’s already true vs unproven

| Seat | Already in tree | Unproven / incomplete |
|------|-----------------|------------------------|
| Bind | `send_lock` + `recv_lock`; order recv→send; send paths locked | Full audit that **every** send and surface-array mutation holds `send_lock`; poll only documented not enforced |
| Face | Same two locks | Same audit; `face.md` still says not thread-safe |
| Broker | Single-thread contract in `broker.h` / ABI | Host must not spawn second thread into poll — **process discipline**, not library lock |
| com IPC | Event pipe from NNG/QUIC threads → main read | Correct pattern; keep seat logic off those threads |

### 4.5 Out of scope for this phase

- Multi-threaded broker / shared `facade_broker_t` across threads  
- Replacing NNG/QUIC internal threads  
- Go-like channels, fiber runtimes, lock-free session SM  
- Making concrete faces multi-threaded for its own sake  

---

## 5. Work breakdown (after decision = C)

Order is deliberate: **contracts → truthfulness → holes → tests → PLAN tick**. No big-bang lock rewrite.

### W0 — Freeze contracts (doc-only PR-sized)

- Single normative section (suggested: `facade/doc/concurrency.md` **or** expand `abi.md` + cross-links).  
- Three tables: **C1 thread**, **C2 re-enter**, **C3 instance** — per seat (broker / bind / face / host).  
- State explicitly: *debug logs and journal are unrelated to these contracts.*  
- **Done when:** one page an app author and a face author can both follow; no seat claims more than it delivers.

### W1 — Align every existing doc to C1–C3

- Fix `face.md` “not thread-safe” vs `writing_facades` / plans.  
- Tighten bind “thread-safe” → send-safe + poll ownership + re-entry rules.  
- `writing_apps` / `writing_bindings` / `writing_facades` share the same three sentences (no drift).  
- `bind/plan.md`, `face/plan.md`, `faces/plan.md` point at the normative section.  
- **Done when:** `rg Thread` across `facade/doc` + plans shows **one** story.

### W2 — Re-entrancy enforcement (minimal code)

- Per-handle flags: `in_drain` / `in_callback` (bind + face).  
- Debug or always-on: nested `poll`/`drain` → error return + `log_error` (not silent deadlock).  
- Optional: assert lock order if a lock is ever taken wrong (debug builds only).  
- Confirm `fire_surface_ready` and face `on_*` never hold the lock that the forbidden re-entry would need.  
- **Done when:** nested drain is impossible to hit by accident; lifecycle + squiz tests still green.

### W3 — Instance-safety fixes (minimal code)

Priority order:

1. **`g_staged` → per-connection** (or explicit single-connection API + document).  
2. **Static return buffers** (`i18n` lang, parser `errmsg`) → caller buffer or heap + ownership rule (ABI already cares about lifetimes).  
3. **`g_log_session`** → document “process-wide tag” **or** thread through handle (only if cheap).  
4. Sweep remaining `static` mutable state in bind/face/broker public paths.  

**Done when:** two face conns or two binds in one test process do not share stage/error/lang storage; ABI “no globals” holds for seat state.

### W4 — Contract tests (prove, don’t preach)

New or extended under `test/` (temp/logs per repo rules):

| Test | Asserts |
|------|---------|
| Bind send-from-other-thread | Send var/signal while main blocks in poll; no crash; message arrives |
| Nested drain | Second `facade_bind_poll` from callback → defined error, no deadlock |
| Face send-from-callback | `on_var` → `facade_face_send_var*` works (existing pattern) |
| Nested face drain | Forbidden path returns error |
| Instance isolation | Two bind or two face handles; stages/errors not shared |
| Broker | Still **single-thread only** — no new MT test; optional “wrong thread” is host discipline |

Keep **`test/lifecycle` 20/20** and **`test/squiz`** green after every broker/bind/face change.

### W5 — PLAN / demo checklist

- PLAN Phase 5 Thread-safety row → pass/fail against W0–W4.  
- Demo-done “decisions recorded” already partially ticked — update with **frozen C1–C3**.  
- Risks: replace “half-done” with “contracts frozen; remaining gaps listed.”

---

## 6. Suggested decision text (for PLAN / memory)

> **Phase 5 concurrency decision (proposed):**  
> Broker remains a **single-threaded, non-re-entrant** pump (`broker.h` / `abi.md`).  
> Bind and face are **instance-based**: **send from any thread**, **poll/drain and callbacks on one owner thread**, **no nested drain**, **callbacks may send but not re-enter recv**.  
> **Instance-safety:** no mutable function-static seat state (fix `g_staged`, static error/lang buffers).  
> **Not** multi-threaded broker; **not** a Go-style concurrency runtime.  
> Implementation = document contracts + close listed gaps + tests (PLAN option C), not a full lock-down of every API.

---

## 7. Done when (this plan)

- [ ] User picks **A / B / C** (recommend **C**)  
- [ ] Normative C1–C3 written and linked from ABI + seat docs  
- [ ] `face.md` contradiction resolved  
- [ ] Re-entrancy nested-drain guard in bind + face  
- [ ] `g_staged` (+ static errmsg/lang) instance-safe  
- [ ] Contract tests green; lifecycle **20/20**  
- [ ] PLAN Phase 5 thread-safety row updated  

## 8. Non-goals

- Multi-thread `facade_broker_poll`  
- Fiber/channel library in-tree  
- Changing wire protocol for concurrency  
- Making all concrete faces multi-threaded  
- Re-introducing the removed Go concurrency HTML as a design doc  
