# Concurrency contracts (C1–C3)

> **Normative** for Phase 5 option C (contract + close gaps).
> Decision: freeze these tables; fix code/docs that violate them.
> Not a multi-threaded broker; not a fiber/channel runtime.
> Debug logs and the app journal are **unrelated** to these contracts
> (see [`debug_logs.md`](debug_logs.md), [`../todo/journal.md`](../todo/journal.md)).

Related: [`abi.md`](abi.md) · [`face.md`](face.md) · [`writing_apps.md`](writing_apps.md) ·
[`writing_bindings.md`](writing_bindings.md) · [`writing_facades.md`](writing_facades.md) ·
[`../PLAN.md`](../PLAN.md) Phase 5

---

## 1. Who runs where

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

## 2. Three contracts

### C1 — Thread-safety (multi-thread *API* use)

| Seat | Contract |
|------|----------|
| **Broker** | **Not thread-safe.** One thread calls all `facade_broker_*` / host poll. Never concurrent. |
| **Bind** | **Instance-safe for send:** `facade_bind_send_*` / admin send may be called from **any thread**. **Poll/drain/registration** only from the thread that owns the handle (or under the documented recv path). |
| **Face lib** | Same shape as bind: **send** any thread; **poll/drain/callback registration** single owner thread. |
| **Faces / apps** | Default **single-threaded**. Multi-thread only if they obey seat contracts above. |

Locks (bind + face): `send_lock` protects all IPC send + surface-array mutations; `recv_lock` protects poll/dispatch/registration. **Lock order:** `recv_lock` → `send_lock` (never reversed).

### C2 — Re-entrancy (calling *into* the library from a callback)

| Seat | Contract |
|------|----------|
| **Broker** | **Not re-entrant.** No `facade_broker_*` from inside ops callbacks (except documented, if any — today: none). |
| **Bind** | **Allowed from callbacks:** send APIs (`send_*`, `close_surface`, …) while **not** holding `send_lock` across the callback. **Forbidden:** nested `facade_bind_poll` / `drain` on the same handle; registering callbacks from inside a callback unless explicitly documented. |
| **Face lib** | **Allowed:** send APIs from `on_*` callbacks (must not re-enter `facade_face_drain` / `poll`). **Forbidden:** nested drain; toolkit calls that re-enter face drain (idle-defer tree rebuild — already a veneer rule). |

**Rule of thumb:** *callbacks may produce outbound messages; they may not re-enter the receive pump.*

Nested `poll`/`drain` returns `FACADE_*_ERR_REENTRANT` and logs an error — it does not deadlock.

### C3 — Instance-safety (no hidden global seat state)

| Requirement | Rule |
|-------------|------|
| Seat state | Hangs off `facade_bind_t` / `facade_face_conn_t` / `facade_broker_t` only |
| Function-level statics that alias across instances | **Forbidden** on seat public paths (tree stage buffers, error strings, language helpers) |
| Two binds / two face conns / squiz embed + tests | Must coexist without shared stage/error/lang storage |
| Logging session id | **Process-global** (`g_log_session`) — one process, one session tag; documented, not seat state |
| Transport registry / once-flags | Init-once OK if never mutated after init |

**Deployment rule stays:** one **broker process** per user/host/socket — that is process topology, **not** a license for C statics inside the library.

---

## 3. What this is *not*

- Multi-threaded `facade_broker_poll` / shared `facade_broker_t` across threads
- Replacing NNG/QUIC internal threads
- Go-like channels, fiber runtimes, lock-free session SM
- Making concrete faces multi-threaded for its own sake
- Changing wire protocol for concurrency

Thread-safety of the **broker ABI**, if ever needed, remains “a new API in a new spec year” ([`abi.md`](abi.md)).
