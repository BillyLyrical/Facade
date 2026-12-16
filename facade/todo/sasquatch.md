# sasquatch — Remote Facade Server

> Status: Proposal (updated for new wire protocol)
> Builds on: `new_wire_plan.md`, `new_wire_COMMANDS.md`, `../doc/network.md`

## What it is

sasquatch is the scalable tier of the facade system:
- **facaded** = local agent (one user, one machine)
- **sasquatch** = remote server (many users, many machines)

```
Local:  App → facaded → Face
Remote: Client → sasquatch → Worker
```

Workers are **external processes** (any language, any binary). Communication via the facade wire protocol over UDS/QUIC.

## Architecture

```
┌─────────────────────────────────────────────────────────┐
│  sasquatch front end                                    │
│                                                         │
│  QUIC/UDS listener                                      │
│       │                                                 │
│       ├── route_table[type]  (indexed dispatch)         │
│       │                                                 │
│       ├── session manager (per-client state)            │
│       │                                                 │
│       └── worker manager (spawn, monitor, restart)      │
│              │                                          │
│              │ IPC (wire protocol over UDS/QUIC)        │
│              ▼                                          │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐   │
│  │  Worker A    │  │  Worker B    │  │  Worker C    │   │
│  │  (external)  │  │  (external)  │  │  (external)  │   │
│  │  own event   │  │  own event   │  │  own event   │   │
│  │  loop        │  │  loop        │  │  loop        │   │
│  └──────────────┘  └──────────────┘  └──────────────┘   │
│                                                         │
│  State store (pluggable): Redis / PostgreSQL / SQLite   │
└─────────────────────────────────────────────────────────┘
```

**Key:** Workers are external processes, not threads. They have their own memory space. Communication is via the wire protocol, not shared memory.

## Wire protocol

Same 16-byte header as facaded. See `new_wire_plan.md` and `new_wire_COMMANDS.md`.

```
[type:u8][session:u32][surface:u16][sub:u8][flags:u8][seq:u32][corr_id:i16]
```

sasquatch adds private command families for worker lifecycle:

### CMD_PRIVATE_0 (0xF8) — Worker lifecycle

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0x00 | WORKER_HELLO | Worker→FrontEnd | OK(sub=WORKER) | Worker identifies, provides listen URI |
| 0x01 | WORKER_READY | Worker→FrontEnd | — | Tree rendered, ready for messages |
| 0x02 | WORKER_HEARTBEAT | Worker→FrontEnd | — | Liveness check (periodic) |
| 0x03 | WORKER_DIED | FrontEnd→Client | — | Worker crashed notification |
| 0x04 | WORKER_RESTART | FrontEnd→Worker | WORKER_READY | Restart worker |
| 0x05 | WORKER_HOT_RELOAD | FrontEnd→Worker | WORKER_READY | Swap worker binary |
| 0x10 | CLIENT_CONNECT | Client→FrontEnd | OK(sub=CLIENT) | Client joins session |
| 0x11 | CLIENT_DISCONNECT | Client→FrontEnd | OK(sub=DISCONNECT) | Client leaves session |
| 0x12 | CLIENT_MIGRATE | FrontEnd→Client | OK(sub=MIGRATE) | Move session to new worker |
| 0x20 | CHAIN_FORWARD | Worker→Worker | — | Pass message downstream |
| 0x21 | CHAIN_BACKWARD | Worker→Worker | — | Pass message upstream |
| 0x22 | CHAIN_ERROR | Worker→FrontEnd | — | Chain broken notification |

## Three-body protocol (worker lifecycle)

Same pattern as local facaded (see `new_wire_COMMANDS.md`), but with workers instead of faces:

```
CLIENT                  FRONT_END                WORKER
  │                        │                       │
  │── HELLO ──────────────→│                       │
  │←── OK_HELLO ───────────│                       │
  │                        │── WORKER_HELLO ──────→│
  │                        │←── WORKER_READY ──────│
  │                        │── NEW_SURFACE ───────→│
  │                        │                       │
  │←── LAST_SURFACE ───────│ (if worker crashes)   │
  │── QUIT or REGISTER ───→│                       │
  │                        │── WORKER_RESTART ────→│
  │                        │←── WORKER_READY ──────│
```

**Worker crash detection:** `waitpid()` + SIGCHLD. Front end detects crash, notifies client with WORKER_DIED, offers restart.

## Worker state management (3 layers)

Workers CAN be stateful. State survival across crashes and hot reloads uses 3 layers:

### Layer 1: Wire protocol replay (face library model)
- Hot reload: front end re-sends NEW_SURFACE, replays VAR_SET from cache
- Fast, no external dependency
- Works for same-server hot reload

### Layer 2: Event log (Erlang event sourcing)
- Crash recovery: replay event log to rebuild state
- Sequential, fast, no network
- Works for same-server crash recovery

### Layer 3: External store (Redis/PostgreSQL)
- Server restart: load state from Redis
- Persistent, survives server restarts
- Works for cross-server migration

Workers choose their durability level:
- Simple worker: Layer 1 only
- Durable worker: Layer 1 + 2
- Persistent worker: Layer 1 + 2 + 3

## Worker modes

| Mode | Description | v0.1 |
|------|-------------|------|
| Heavy | One worker per client. Full isolation. | Yes |
| Light | One worker instance, many clients share. | Later |
| Static | No worker. Front end serves blueprint directly. | Later |

## Routing policies

| Policy | Use case |
|--------|----------|
| round-robin | Simple load balancing (default) |
| latency-aware | Performance-critical apps |
| location-based | Legal requirements, data residency |
| db-shard | Database-heavy apps |
| binary-avail | Mixed worker capabilities |

## Config

```ini
[sasquatch]
port = 54321
cert = /path/to/cert.pem
key = /path/to/key.pem
max_sessions = 4096

[state]
backend = redis
redis_url = redis://localhost:6379

[service:lights]
mode = heavy
app = /usr/local/bin/lights-app
routing = round-robin
timeout = 30
```

## Service discovery

Directory-based: scan `~sasquatch/services/` on startup. Each subdirectory is a service with `config`, optional `blueprint.face`, optional `app/` with worker binary.

## Transports

- **External (client→sasquatch):** QUIC primary, UDS fallback
- **Internal (sasquatch→worker):** NNG over UDS (same machine), QUIC (cross-machine)

## Erlang mapping

| Erlang | sasquatch |
|--------|-----------|
| Process | External worker binary (posix_spawn) |
| Message | Wire protocol (16-byte header) |
| Mailbox | Worker's IPC socket |
| Supervisor | Front end (waitpid + respawn) |
| ETS | Redis/PostgreSQL (external store) |
| Hot code loading | Spawn new binary, kill old |

## Files to create

```
facade/src/sasquatch/
├── sasquatch.h        # Types (session, service, config, worker)
├── main.c             # Entry, QUIC listener, event loop
├── front_end.c        # Load balancer, session routing, dispatch tables
├── policy.c           # Pluggable routing policy engine
├── service.c          # Service directory scan + lookup
├── session.c          # Session table, spawn, relay, cleanup
├── worker.c           # Worker process management (spawn, monitor, restart)
├── config.c           # Config parsing (INI)
├── state.c            # State store interface (pluggable backend)
├── event_log.c        # Event log (append-only, for crash recovery)
├── log.c              # Logging
```

Shared with facaded: `com/wire.h`, `com/transport.c`, `face/face_tree.c`

## v0.1 scope

- Heavy mode only (one worker per client)
- Directory-based service discovery
- Session relay (QUIC ↔ UDS/TCP)
- Worker spawn + cleanup + crash recovery
- Basic config parsing
- Pluggable routing (round-robin)
- Pluggable state (SQLite for testing)
- Worker hot reload (Layer 1: wire replay)
- Blueprint caching (in-memory)
- PSK auth only, no rate limiting, no admin API
