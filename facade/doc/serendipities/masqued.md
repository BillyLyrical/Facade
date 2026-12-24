# facaded Daemon Serendipities

> Extracted from `src/broker/plan.md`, `doc/facaded.md`

facaded is the broker. It owns the database, the config, and the
session lifecycle. It spawns faces, parses blueprints, and routes
messages during setup. After handoff, it steps aside.

```
App A ──BIND──▶ facaded ──FACE──▶ veneer
App B ──BIND──▶ facaded ──FACE──▶ flintlock
Admin ──BIND──▶ facaded ──store──▶ DB
```

## facaded is a matchmaker, not a relay

facaded introduces apps to faces, then gets out of the way. After
OK_SURFACE, the app connects directly to the face. facaded is not
in the data path.

```
Setup:    App → facaded → Face    (facaded mediates)
Handoff:  App ↔ Face              (facaded steps aside)
```

This means:
- **No bottleneck** — facaded doesn't forward every var update
- **No latency** — app ↔ face is direct, one hop
- **No facaded crash affecting data** — facaded dies, existing connections survive
- **Simple routing** — facaded only routes during setup, not ongoing

## Single process, single thread, single event loop

facaded is one process with one thread and one event loop. poll() on
three fds: BIND socket, FACE socket, and (optionally) QUIC socket.

```c
while (running) {
    poll(fds, nfds, timeout);
    // handle BIND events (app connections, messages)
    // handle FACE events (face connections, messages)
    // handle QUIC events (remote connections)
}
```

No threads. No locks. No thread safety concerns in the broker itself.
The complexity lives in the session state machine, not in concurrency.

This means:
- **Predictable** — events processed in order, no races
- **Debuggable** — one stack trace, no thread interleaving
- **Simple** — no mutexes, no deadlocks, no atomics
- **Fast enough** — poll() returns instantly when events arrive

## facaded is the sole owner of DB and config

No other process reads or writes the database or config file. facaded
opens the DB on startup, closes it on shutdown. All access goes through
the store module.

This means:
- **No locking** — single writer, no WAL needed
- **No corruption** — no concurrent access
- **Consistent** — all reads see the same state
- **Simple** — no distributed consensus, no replication

Admin apps modify the DB through CMD_* commands. They never touch the
file directly. The store module is the only thing that touches SQLite.

## The session state machine

```
INIT → WAITING_FACE → WAITING_READY → RUNNING → CLOSING → DEAD
                                      ↕
                                  REPLACING
```

Each state is driven by IPC events. No polling, no timers (except
timeout guards). The state machine advances when messages arrive.

| State | Trigger | Next |
|-------|---------|------|
| INIT | App connects | WAITING_FACE (after HELLO+REGISTER) |
| WAITING_FACE | FACE sends FACE_HELLO | WAITING_READY |
| WAITING_READY | FACE sends FACE_READY | RUNNING |
| RUNNING | Face swap / hot reload | REPLACING |
| RUNNING | App disconnects or FACE crashes | CLOSING or DEAD |
| CLOSING | Close handshake done | DEAD |
| Any | Timeout | DEAD |

This means:
- **Each session is independent** — no shared state between sessions
- **State transitions are atomic** — one message, one transition
- **Timeouts are safety nets** — not the normal path
- **DEAD is terminal** — session is cleaned up, slot reused

## FACE processes are shared

One FACE process per face type (e.g., "veneer"). Multiple app sessions
share the same FACE process. `ref_count` tracks usage.

```
App A (session 1) ──→ veneer (ref_count=2)
App B (session 2) ──→ veneer (ref_count=2)
App C (session 3) ──→ flintlock (ref_count=1)
```

When the last app disconnects from a FACE, ref_count hits 0, and
facaded kills the FACE process.

This means:
- **Efficient** — one veneer process for 10 apps, not 10 processes
- **Isolated** — different face types are separate processes
- **Clean shutdown** — FACE dies when no one needs it
- **Crash isolation** — veneer crash doesn't affect flintlock

## The blueprint pipeline

```
App sends blueprint text/name
  → bp_resolve() — DB lookup, filesystem scan, inline text
  → facade_parse() — flat-array AST
  → facade_validate() — schema check
  → i18n_translate_tree() — @key replacement
  → facade_emit() — binary widget tree
  → NEW_SURFACE to FACE
```

Four independent passes. Each pass is a function call. No callbacks,
no streaming, no async. Parse → validate → translate → emit → send.

This means:
- **Each pass is testable** — call it, check the result
- **Pipeline is deterministic** — same input → same output
- **Passes are composable** — skip translate for same-language
- **Errors are caught early** — validate before emit

## The admin gate

Admin access is determined at HELLO time from the config whitelist.
`is_admin` is set once and never changes for the session.

```ini
[prefs]
admin = groucho, fonzie
```

The whitelist is ONLY in config, never in the DB. This prevents a
compromised DB from escalating privileges.

This means:
- **Config is root of trust** — can't be changed via CMD_*
- **DB is operational state** — changed via CMD_*
- **No privilege escalation** — DB can't grant admin access
- **Recovery is simple** — edit config, restart facaded

## Crash recovery is automatic

When a FACE process crashes:

1. facaded detects disconnect on FACE socket
2. For each RUNNING session using that FACE:
   a. Mark surface REPLACING with reason FACE_RESTARTED
   b. Spawn new FACE process
3. New FACE connects → FACE_HELLO → NEW_SURFACE → FACE_READY
4. FACE_READY sends OK_SURFACE(new_uri, FACE_RESTARTED) to the app
5. App's bind library reconnects to the new URI, replays var cache

The app never knows the FACE crashed. The vars are cached. The replay
is automatic. The user sees a brief flicker at most.

If respawn fails, the session gets CMD_FACE_CRASHED (old behavior).
No silent failure — the app knows.

## Hot reload is per-surface

`session_switch_face()` operates on surfaces, not sessions. It:
1. Iterates all RUNNING sessions
2. For each: sets `switch_face_type`, spawns new FACE
3. New FACE connects → resolves blueprint → sends NEW_SURFACE
4. FACE_READY sends OK_SURFACE(new_uri, FACE_SWAP) to the app
5. Old FACE ref_count decremented, killed if zero

The app never stops. The vars are cached. The replay is automatic.

## Timeouts are safety nets

Grace periods live in config (`[broker]` section, milliseconds):

| Timeout | Default | Trigger |
|---------|---------|---------|
| close_grace_ms | 5000 | Surface close handshake — app/face decision window |
| prompt_grace_ms | 30000 | Reopen prompt — user thinking time on "close anyway?" |
| face_kill_ms | 20000 | Idle face after ref_count hits 0 — SIGTERM then reap |

Timeouts are not the normal path. They protect against hung FACE
processes. On timeout: send ERROR to app, kill FACE, session DEAD.

This means:
- **No hanging sessions** — timeout cleans up
- **No zombie processes** — SIGTERM → SIGKILL
- **User sees error** — not a silent hang

## Shutdown is orderly

```
SIGTERM received (or CMD_SHUTDOWN from admin)
  → g_running = 0, stop accepting new connections
  → peer_shutdown() — drain/close peer links
  → SIGTERM all FACE processes
  → free sessions
  → close BIND/FACE/QUIC sockets
  → exit(0)
```

Every resource is cleaned up. No stale sockets. No corrupted DB.
Orderly shutdown. Faces get SIGTERM and are reaped by the system;
a straggler face that ignores SIGTERM dies with its parent's socket
teardown anyway.

## facaded is the system's root of trust

Everything flows through facaded during setup:
- App identity (from SO_PEERCRED → /proc/pid/exe)
- Blueprint resolution (DB → filesystem → inline)
- FACE selection (config default or per-app logic)
- Admin access (config whitelist)
- Session lifecycle (state machine)

After handoff, facaded steps aside. But during setup, it's the
authority. It decides who connects, what blueprint they get, which
FACE renders it, and whether they're admin.

This means:
- **Security boundary** — facaded enforces access control
- **Trust anchor** — app identity comes from the kernel via facaded
- **Policy enforcement** — config rules applied at connection time
- **Audit point** — all setup traffic goes through facaded

## facaded is replaceable

The broker is a reference implementation. The wire protocol is the
contract, not the broker. A different broker could:
- Use a different database (PostgreSQL instead of SQLite)
- Run on a different OS (macOS, Windows, embedded)
- Use a different transport (TCP, WebSocket, Bluetooth)
- Implement different policy (LDAP auth, OAuth, RBAC)
- Scale differently (multi-process, distributed, clustered)

As long as it speaks the wire protocol, apps and faces work with it.
The protocol is the contract. The broker is the implementation.

## The daemon is the contract

Everything above the daemon (apps, faces, admin tools) is user code.
Everything below (IPC, transport, wire protocol) is infrastructure.

The daemon is the single point of agreement. Apps connect to it.
Faces connect to it. Admin apps manage through it. The database
lives in it. The config feeds it.

If facaded is running, the system works. If it's not, nothing connects.
The daemon is the heart of the system.
