# sasquatch — Apache httpd for Masque

> Status: Proposal
> Date: 2026-07-13
> Builds on: `proxy.md`, `browsing.md`, `scale.md`, `transports.md`
> Related: `proxy.md` (transport, handoff, relay, security)

## What it is

sasquatch is a standalone server for remote masque services. It's
for apps on machines you don't own, where you don't control masqued.

sasquatch is the scalable tier of the masque system:
- **masqued** = local agent (one user, one machine)
- **sasquatch** = remote server (many users, many machines)

**Note:** `masque://` is one way to do remote connects, but not the only
way. Other remote patterns exist (direct QUIC, SSH tunnels, relay
chains) — see `proxy.md` for transport architecture. sasquatch is the
server that enables any of these remote patterns.

**Local = native GUI** (you own the machine):
```
App → masqued → Facade
```

**Remote = web** (you don't own the machine):
```
Facade → masqued → QUIC → sasquatch → Worker
```

Users use both. Like native apps and web apps.

sasquatch is designed for:
- **Multi-user** — many concurrent sessions
- **Multi-machine** — workers can be on different machines
- **Any language** — workers are separate binaries
- **Hot reload** — swap worker code without dropping sessions
- **Pluggable routing** — load balancing, latency-aware, location-based
- **Pluggable state** — SQLite, Redis, PostgreSQL, S3
- **Inter-app comms** — workers communicate via internal IPC
- **Worker management** — spawn, monitor, restart, hot reload
- **State management** — pluggable backends, big data pointers
- **Object store** — content-addressed big data (S3, local)
- **Blueprint caching** — parsed blueprints cached for performance

## Why sasquatch exists

masqued is the user's agent and shield. It manages local sessions,
spawns facades, handles UDS connections. But masqued is designed for
one user on one machine.

**Note:** masqued can sorta do all this anyway. It already has QUIC support,
session management, spawn logic, and can handle multiple connections.
sasquatch is really about:
1. **Security isolation** — masqued stays local, sasquatch faces the internet
2. **Service-oriented** — named services with directory-based config
3. **Multi-user** — many concurrent sessions, not just one user
4. **Scale** — designed for rack/cloud deployments
5. **Worker management** — spawn, monitor, restart, hot reload
6. **Pluggable routing** — load balancing, latency-aware, location-based
7. **State management** — pluggable backends, big data pointers
8. **Inter-app comms** — workers communicate via internal IPC

When you want to serve apps over the network — to phones, to other
machines, to teams — you need a sasquatch.

| masqued | sasquatch |
|---------|-----------|
| Local agent | Remote server |
| UDS only | QUIC + UDS/TCP |
| One user | Many users |
| Never exposed | Internet-facing |
| Spawns facades | Spawns workers (any language) |
| User's machine | Rack of servers |
| Simple routing | Pluggable policy engine |
| In-process state | External store (pluggable) |
| Blueprint reload | Worker hot reload |
| Inter-app comms (nice-to-have) | Inter-app comms (core feature) |
| Single process | Front end + backend workers |
| No state management | Pluggable state + object store |
| No worker management | Full worker lifecycle management |
| No object store | Pluggable object store (S3, local) |
| No blueprint caching | Blueprint caching |

## Code location

`sasquatch` code goes in `masque/src/sasquatch/` — part of the masque
ecosystem, shares code with masqued (wire protocol, IPC, transport),
but builds as a separate binary.

Shared code with masqued:
- `com/wire.h` — wire protocol types and opcodes
- `com/ipc_server.c` / `ipc_client.c` — IPC implementation
- `com/transport.c` — transport abstraction
- `face/face_tree.c` — binary tree parser (for parsing worker blueprints)

sasquatch-specific code:
- `sasquatch/front_end.c` — load balancer, session routing
- `sasquatch/policy.c` — pluggable routing policy engine
- `sasquatch/worker.c` — worker process management
- `sasquatch/state.c` — state store interface
- `sasquatch/objects.c` — object store interface

## Architecture

### Local (default, unchanged)

```
App → masqued → Facade
```

Everything works over UDS. No sasquatch needed.

### Remote (sasquatch)

```
┌─────────────────────────────────────────────────────────────────┐
│  sasquatch server (remote, optional)                            │
│                                                                 │
│  ┌─────────────────────────────────────────────────────────┐   │
│  │  Front End (Load Balancer)                              │   │
│  │                                                         │   │
│  │  QUIC listener (:54321)                                 │   │
│  │       │                                                 │   │
│  │       ├── service registry (directory scan)             │   │
│  │       │                                                 │   │
│  │       ├── session manager                               │   │
│  │       │     ├── session 1: lights-app (pid 1234)        │   │
│  │       │     ├── session 2: thermostat (pid 1235)        │   │
│  │       │     └── session 3: dashboard (pid 1236)         │   │
│  │       │                                                 │   │
│  │       └── pluggable policy engine                       │   │
│  │             ├── load balancing (round-robin, least-conn)│   │
│  │             ├── latency-aware routing                   │   │
│  │             ├── location-based (legal requirements)     │   │
│  │             ├── DB sharding (data locality)             │   │
│  │             └── binary availability (worker caps)       │   │
│  └─────────────────────────────────────────────────────────┘   │
│                           │                                     │
│                           │ internal IPC (NNG/QUIC)             │
│                           ▼                                     │
│  ┌─────────────────────────────────────────────────────────┐   │
│  │  Backend Workers (separate binaries, any language)      │   │
│  │                                                         │   │
│  │  ├── worker 1: lights-app (C)                           │   │
│  │  ├── worker 2: thermostat (Python)                      │   │
│  │  ├── worker 3: dashboard (Go)                           │   │
│  │  └── worker N: ... (Rust, etc.)                         │   │
│  │                                                         │   │
│  │  Managed by OS kernel. Spawned/monitored by sasquatch.  │   │
│  │  Hot reloadable.                                        │   │
│  └─────────────────────────────────────────────────────────┘   │
│                           │                                     │
│                           │ state storage                       │
│                           ▼                                     │
│  ┌─────────────────────────────────────────────────────────┐   │
│  │  State Store (pluggable backend)                        │   │
│  │                                                         │   │
│  │  ├── SQLite (local testing)                             │   │
│  │  ├── Redis (production, fast)                           │   │
│  │  ├── PostgreSQL (distributed, queryable)                │   │
│  │  └── S3/MinIO (big data objects)                        │   │
│  │                                                         │   │
│  │  GUI state = small data (vars, settings)                │   │
│  │  Big data = pointers to object store (images, files)    │   │
│  └─────────────────────────────────────────────────────────┘   │
│                                                                 │
└─────────────────────────────────────────────────────────────────┘
```

## Front End (Load Balancer)

The front end is the entry point for remote clients. It:
- Accepts QUIC connections from remote clients (masqued/facades)
- Assigns requests to backend workers
- Routes messages between clients and workers
- Manages session lifecycle

### Pluggable Policy Engine

The front end routes requests based on a pluggable policy engine.
Each service can have its own routing policy:

```ini
[service:lights]
routing = round-robin          ; simple load balancing

[service:thermostat]
routing = latency-aware        ; route to fastest worker

[service:dashboard]
routing = location-based       ; legal requirements, data residency

[service:analytics]
routing = db-shard             ; data locality for DB queries
```

Policy considerations:
- **Load** — worker CPU/memory usage
- **Latency** — worker response time
- **Location** — legal requirements, data residency
- **DB sharding** — data locality
- **Binary availability** — worker capabilities (which binaries are installed)

### Session Management

Each client session maps to a backend worker. The front end:
- Tracks active sessions
- Routes messages by session ID
- Handles worker failures (reassign to another worker)
- Supports hot reload (swap worker without dropping session)

## Backend Workers

Workers are separate binaries managed by the OS kernel. They can be
written in any language. sasquatch spawns, monitors, and restarts them.

### Worker Lifecycle

```
sasquatch starts
    → scans service directories
    → spawns worker processes
    → monitors via heartbeat
    → restarts on crash (configurable strategy)
    → hot reloads on config change
```

### Worker Modes

**Heavy mode (v0.1):** One worker per client connection. Full isolation.
```
Client A ←→ sasquatch ←→ Worker A
Client B ←→ sasquatch ←→ Worker B
```

**Light mode (later):** One worker instance, many clients share it.
```
Client A ─┐
Client B ─┼→ sasquatch ←→ Worker (single)
Client C ─┘
```

**Static mode (later):** No worker. Broker serves blueprint directly.
```
Client ←→ sasquatch ←→ (blueprint only)
```

### Worker State

Workers can be stateless or stateful:
- **Stateless** — state in external store (Redis, etc.). Any worker handles any request.
- **Stateful** — state in worker process. Client affinity needed.

The dev decides. sasquatch supports both.

## Internal IPC

Front end communicates with backend workers via internal IPC.
Same wire protocol as external, pluggable transport:

| Transport | Use case | Latency |
|-----------|----------|---------|
| NNG over UDS | Same machine | ~0 |
| QUIC | Cross-machine | ~1ms |
| TCP | Fallback | ~1ms |

The internal IPC is transparent to clients. They see the same wire
protocol whether talking to front end or directly to a worker.

## State Model

### GUI State (small data)

Vars, settings, UI state — small data indexed by session/surface ID.
Stored in fast key-value store (Redis, SQLite).

```c
// Session state example
typedef struct {
    uint32_t session_id;
    uint32_t surface_id;
    char vars[MAX_VARS][VAR_NAME_LEN];
    // ... small, fast, indexed by ID
} session_state_t;
```

### Big Data (pointers)

Images, files, large payloads — stored in object store (S3, MinIO).
Referenced by content hash (SHA-256) for deduplication.

```c
// Big data pointer example
typedef struct {
    char hash[65];           // SHA-256 of content
    uint32_t size;           // bytes
    char store_uri[256];     // s3://bucket/key
} data_pointer_t;
```

### Pluggable Backends

| Backend | Latency | Persistence | Use case |
|---------|---------|-------------|----------|
| SQLite | ~1ms | Yes | Local testing |
| Redis | ~1ms | Optional | Production |
| PostgreSQL | ~5ms | Yes | Distributed |
| S3/MinIO | ~10ms | Yes | Big data objects |

The dev chooses the backend. sasquatch provides the interface.

## Connection Flow

### Relay mode (masqued stays in path)

```
1. Facade → masqued (UDS) — via --masqued-socket
2. masqued → sasquatch (QUIC) — masqued proxies
3. sasquatch looks up service
4. sasquatch applies routing policy (round-robin, latency, etc.)
5. sasquatch assigns to worker
6. Worker → sasquatch (UDS/TCP, local to server)
7. Messages: facade ↔ masqued ↔ sasquatch ↔ worker
8. State: worker ↔ sasquatch ↔ state store (Redis, etc.)
9. Objects: worker ↔ sasquatch ↔ object store (S3, etc.)
10. Cache: sasquatch checks blueprint cache before parsing
```

Facade only needs `--masqued-socket`. masqued handles the remote.

### Direct mode (handoff, later)

```
1. Facade → masqued (UDS) — via --masqued-socket, initial setup
2. masqued → sasquatch (QUIC) — setup, get sasquatch URI
3. masqued → facade: "here's sasquatch's QUIC address"
4. Facade → sasquatch (QUIC) — via --connect masque://...
5. sasquatch applies routing policy
6. sasquatch assigns to worker
7. Messages: facade ↔ sasquatch ↔ worker (no masqued)
8. State: worker ↔ sasquatch ↔ state store (Redis, etc.)
9. Objects: worker ↔ sasquatch ↔ object store (S3, etc.)
10. Cache: sasquatch checks blueprint cache before parsing
```

Facade needs both flags:
- `--masqued-socket` — for local masqued (initial setup, auth)
- `--connect masque://...` — for remote sasquatch (data path)

**Start with relay mode. Add direct mode later.**

## Service discovery

sasquatch scans service directories on startup. Each subdirectory
is a service. When masqued connects, it queries "what services do you
have?" and caches the list.

```
~sasquatch/services/
├── lights/
│   ├── config              # service config (routing, timeout, etc.)
│   ├── blueprint.masque    # optional, for static mode
│   └── app/                # optional, worker binary location
│       └── lights-app
├── thermostat/
│   ├── config
│   └── app/
│       └── thermostat
└── dashboard/
    ├── config
    └── app/
        └── dashboard
```

### Worker management

sasquatch manages worker lifecycle:
- **Spawn** — start worker process on first client connection
- **Monitor** — heartbeat, detect crashes
- **Restart** — configurable strategy (one-for-one, one-for-all)
- **Hot reload** — swap worker code without dropping sessions
- **Shutdown** — graceful shutdown on service removal

Worker processes are separate binaries. They can be written in any
language. sasquatch communicates with them via the masque wire protocol.

### Routing policies

| Policy | When to use | Example |
|--------|-------------|---------|
| round-robin | Simple load balancing | Default, works everywhere |
| latency-aware | Performance-critical apps | Real-time GUIs |
| location-based | Legal requirements | Data residency laws |
| db-shard | Database-heavy apps | Analytics, reporting |
| binary-avail | Mixed worker capabilities | Heterogeneous clusters |

### State management

sasquatch manages state via pluggable backends:
- **SQLite** — default for testing, single-machine
- **Redis** — production, fast, optional persistence
- **PostgreSQL** — distributed, queryable, full ACID

State is indexed by session/surface ID. GUI state is small (vars,
settings). Big data uses pointers to object store (S3, MinIO).

### Object store

sasquatch manages big data via pluggable object backends:
- **Local filesystem** — default for testing
- **S3/MinIO** — production, scalable
- Content-addressed (SHA-256 hash) for deduplication

Objects are referenced by hash, not by path. Immutable. Cacheable.

### Blueprint caching

sasquatch caches parsed blueprints for performance:
- Parsed trees stored in memory (reference counted)
- Cache hit avoids re-parsing (10x faster)
- Cache invalidation on blueprint change
- Shared across sessions using same blueprint

## Directory layout

**Note:** These are suggestions. Paths are configurable. Let the
community/unix-greybeard decide what works best for their deployment.

```
~sasquatch/                        # Home directory (sasquatch user owns everything)
├── config                         # Global server config
├── certs/
│   ├── server.pem                 # TLS certificate
│   └── server-key.pem             # TLS private key
├── services/                      # Service directories
│   ├── lights/
│   │   ├── config                 # Service config (routing, timeout, etc.)
│   │   ├── blueprint.masque       # Optional blueprint (for static mode)
│   │   └── app/                   # Worker binary (optional, for managed mode)
│   │       └── lights-app
│   ├── thermostat/
│   │   ├── config
│   │   └── app/
│   │       └── thermostat
│   └── dashboard/
│       ├── config
│       └── app/
│           └── dashboard
├── run/                           # Runtime state (PID files, sockets)
│   ├── sasquatch.pid
│   └── workers/                   # Worker PID files
│       ├── lights-app.pid
│       └── thermostat.pid
├── state/                         # State store (if using SQLite)
│   └── sessions.db
├── objects/                       # Object store (if using local filesystem)
│   ├── ab/cdef1234...             # Content-addressed objects
│   └── 56/7890abcd...
├── cache/                         # Blueprint cache
│   └── *.masque                   # Parsed blueprints
├── log/
│   └── sasquatch.log
└── tmp/                           # Temporary files
    └── *.tmp                      # Session intermediates
```

## Config format

```ini
; ~sasquatch/config
[sasquatch]
port = 54321
cert = ~sasquatch/certs/server.pem
key = ~sasquatch/certs/server-key.pem
psk = s3cret-k3y                ; optional pre-shared key
log = ~sasquatch/log/sasquatch.log
max_sessions = 4096
socket_dir = ~sasquatch/run      ; where UDS sockets live
cache_dir = ~sasquatch/cache     ; blueprint cache

[state]
backend = redis                  ; sqlite | redis | postgresql
redis_url = redis://localhost:6379
; postgresql_url = postgres://user:pass@host/db

[objects]
backend = s3                     ; s3 | minio | local
s3_bucket = masque-objects
s3_region = us-east-1
; local_path = ~sasquatch/objects

[cache]
enabled = true
max_size = 1024                  ; max cached blueprints
ttl = 3600                       ; cache entry TTL in seconds

; ~sasquatch/services/lights/config
[service]
mode = heavy                    ; heavy = one app per facade
app = /usr/local/bin/lights-app
args = --config /etc/lights.conf
blueprint = blueprint.masque    ; optional, relative to service dir
timeout = 30                    ; spawn timeout in seconds
routing = round-robin           ; round-robin | latency | location | shard

; Worker management
[worker]
restart_strategy = one-for-one  ; one-for-one | one-for-all | rest-for-one
heartbeat_interval = 10         ; seconds between heartbeats
max_restarts = 5                ; max restarts before giving up
hot_reload = true               ; enable hot reload on config change
```

## Service modes

### v0.1: Heavy mode only

One worker per client connection. Full isolation. Simple to implement.

```
Client A ←→ sasquatch ←→ Worker A
Client B ←→ sasquatch ←→ Worker B
```

### Later: Light mode

One worker instance, many clients share it. Requires thread-safe bind lib.

```
Client A ─┐
Client B ─┼→ sasquatch ←→ Worker (single)
Client C ─┘
```

### Later: Static mode

No worker. Broker serves blueprint directly. Trivial to add.

```
Client ←→ sasquatch ←→ (blueprint only)
```

### Routing policies

| Policy | When to use | Example |
|--------|-------------|---------|
| round-robin | Simple load balancing | Default, works everywhere |
| latency-aware | Performance-critical apps | Real-time GUIs |
| location-based | Legal requirements | Data residency laws |
| db-shard | Database-heavy apps | Analytics, reporting |
| binary-avail | Mixed worker capabilities | Heterogeneous clusters |

## Wire protocol

Same as masqued. sasquatch reuses the masque wire protocol:
- `[uint8 msg_type][uint16 surface_id][payload...]`
- Same opcodes: HELLO, REGISTER, NEW_SURFACE, VAR, SIGNAL, etc.
- sasquatch is a transparent relay — it doesn't interpret messages

### Inter-app comms opcodes (shared with masqued)

| Opcode | Name | Purpose |
|--------|------|---------|
| 80 | MSG_CROSSAPP_CONNECT | Initial connection, handshake |
| 81 | MSG_CROSSAPP_VAR_GET | Read a var from other app |
| 82 | MSG_CROSSAPP_VAR_SET | Write a var to other app |
| 83 | MSG_CROSSAPP_SIGNAL | Send signal to other app |

See `inter_app_comms.md` for the full inter-app communication design.

## What sasquatch does

**Like Apache, it's a server.** It:
- Listens on a port
- Accepts connections
- Serves content (worker processes)
- Config-driven
- Handles many concurrent sessions
- Manages worker lifecycle (spawn, monitor, restart, hot reload)
- Routes requests via pluggable policy engine
- Stores state in pluggable backends
- Handles big data via object store pointers

**What it does NOT do:**
- No masqued involvement (sasquatch is standalone)
- No blueprint parsing (workers do that)
- No widget rendering (facades do that)
- No inter-app routing (workers handle their own IPC via internal IPC)
- No state management (pluggable backends handle that)
- No big data storage (object store handles that)
- No UI (sasquatch is headless, workers provide the UI)
- No app logic (workers handle that)
- No authentication (PSK only, no mTLS yet)
- No rate limiting (planned for later)
- No admin API (planned for later)

## Transports

sasquatch uses transport abstraction for flexible communication:

### External (client → sasquatch)
- **QUIC** — primary transport for remote clients (masqued/facades)
- **UDS** — fallback for same-machine clients

### Internal (sasquatch → workers)
- **NNG over UDS** — same-machine workers (fast, simple)
- **QUIC** — cross-machine workers (containers, VMs)
- **TCP** — fallback for restricted networks

See `transports.md` for the transport architecture.

## Relationship with masqued

sasquatch and masqued are two tiers of the same system:

| Aspect | masqued | sasquatch |
|--------|---------|-----------|
| Role | Local agent | Remote server |
| Users | One user | Many users |
| Scale | Single machine | Multi-machine |
| Workers | Facades only | Any binary (any language) |
| State | In-process | External store (pluggable) |
| Hot reload | Blueprints + stylesheets | Worker apps |
| Routing | Simple (direct) | Pluggable policy engine |
| Inter-app comms | Nice-to-have | Core feature |
| Concurrency | Event loop + workers | Event loop + workers (same) |
| Wire protocol | Shared | Shared |
| Architecture | Single process | Front end + backend workers |
| State management | In-process | Pluggable state + object store |
| Worker management | Facades only | Full lifecycle (spawn, monitor, restart) |
| Object store | None | Pluggable (S3, local) |
| Blueprint caching | None | In-memory, reference counted |
| Rate limiting | None | Per-client rate limiting |
| Multi-language | C only | Any language with wire protocol |
| Cross-language interop | None | Wire protocol bridging |
| Event-driven | None | Event-driven worker routing |
| Event sourcing | None | Append-only event log |
| Event replay | None | Event log replay |
| Audit | None | Event log audit |
| Compliance | None | Audit logging + compliance |
| Tests | Basic | Comprehensive (unit + integration) |
| Performance targets | None | Defined (latency, throughput) |
| Documentation | Basic | Comprehensive (architecture, API, config) |
| Examples | None | Simple, stateful, SubSurface, inter-app, multi-tenant, scaling, security, rate-limiting, caching, hot-reload, state, objects, multi-lang, cross-lang, event-driven, event-sourcing, event-replay, audit, compliance |

They share the wire protocol but can diverge in implementation.
One pioneers, the other adopts later.

## Inter-App Communication

sasquatch enables inter-app communication at scale:
- Front end routes messages between clients and workers
- Workers can communicate with each other via internal IPC
- State is shared via external store (not in-process)
- Session IDs from the masque protocol enable cross-worker communication
- SubSurface widget allows embedding one app's UI inside another

### Wire protocol additions

| Opcode | Name | Purpose |
|--------|------|---------|
| 80 | MSG_CROSSAPP_CONNECT | Initial connection, handshake |
| 81 | MSG_CROSSAPP_VAR_GET | Read a var from other app |
| 82 | MSG_CROSSAPP_VAR_SET | Write a var to other app |
| 83 | MSG_CROSSAPP_SIGNAL | Send signal to other app |

### Inter-app patterns

**SubSurface** — embed another app's UI:
```
Parent App → SubSurface[ app("fonzie") ] → sasquatch → Fonzie Worker
```

**Service apps** — request capabilities:
```
App → sasquatch → FilePicker Worker → sasquatch → App
```

**Admin monitoring** — groucho monitors:
```
Groucho → sasquatch → Any Worker → sasquatch → Groucho
```

**Cross-worker communication** — workers talk to each other:
```
Worker A → sasquatch → Worker B (via internal IPC)
```

**Shared state** — workers share state via external store:
```
Worker A → sasquatch → State Store (Redis) ← sasquatch ← Worker B
```

**Object sharing** — workers share big data via object store:
```
Worker A → sasquatch → Object Store (S3) ← sasquatch ← Worker B
```

**Service mesh** — complex workflows:
```
App A → sasquatch → FilePicker → sasquatch → Clipboard → sasquatch → Notification
```

**Event streaming** — real-time data:
```
Sensor → sasquatch → Dashboard Worker (push updates)
```

**Multi-tenant** — isolated apps per user:
```
User A → sasquatch → Worker A (isolated state)
User B → sasquatch → Worker B (isolated state)
```

**Load balancing** — distribute across workers:
```
Client → sasquatch → Worker 1 (round-robin)
Client → sasquatch → Worker 2 (round-robin)
Client → sasquatch → Worker 3 (round-robin)
```

**Session handoff** — transfer between workers:
```
Worker A → sasquatch → Worker B (hot swap)
```

**Rate limiting** — protect workers from overload:
```
Client → sasquatch → rate limit check → Worker
```

**Caching** — cache frequently accessed data:
```
Client → sasquatch → cache hit → response
Client → sasquatch → cache miss → worker → cache store → response
```

**Hot reload** — swap worker code without downtime:
```
Client → sasquatch → old worker → hot reload → new worker → Client
```

**State persistence** — survive worker crashes:
```
Worker A → sasquatch → State Store (Redis) ← sasquatch ← Worker B (restart)
```

**Object persistence** — survive worker crashes:
```
Worker A → sasquatch → Object Store (S3) ← sasquatch ← Worker B (restart)
```

**Multi-language** — workers in different languages:
```
Client → sasquatch → Python Worker
Client → sasquatch → Go Worker
Client → sasquatch → Rust Worker
```

**Cross-language interop** — workers talk across languages:
```
Python Worker → sasquatch → Go Worker
Rust Worker → sasquatch → C Worker
```

**Event-driven architecture** — reactive workers:
```
Sensor → sasquatch → Event Worker (push updates to Dashboard)
```

**Event sourcing** — event log for audit:
```
Client → sasquatch → Event Log (append-only)
Worker → sasquatch → Event Log (read for replay)
```

**Event replay** — reconstruct state from log:
```
Event Log → sasquatch → Worker (replay events to rebuild state)
```

**Event audit** — compliance logging:
```
Client → sasquatch → Event Log (audit trail)
Worker → sasquatch → Event Log (compliance check)
```

**Audit logging** — compliance and forensics:
```
Client → sasquatch → Audit Log (immutable record)
Worker → sasquatch → Audit Log (compliance report)
```

**Compliance reporting** — regulatory compliance:
```
Client → sasquatch → Compliance Log (regulatory record)
Worker → sasquatch → Compliance Log (audit trail)
```

See `inter_app_comms.md` for the full inter-app communication design.
See `subsurface.md` for the SubSurface widget design.

## Scalability

UDS is fine for single-server deployments. For cloud/rack:
- Workers might be in containers on different machines
- Need TCP/QUIC for cross-machine communication
- Use transport abstraction for flexible worker communication
- Pluggable state backends for different deployment scales
- Pluggable routing for load balancing across workers

### Scaling path

```
v0.1: Single sasquatch, multiple workers (same machine)
    → Heavy mode, round-robin routing, SQLite state

v0.2: Single sasquatch, multiple workers (cross-machine)
    → QUIC internal IPC, Redis state, latency-aware routing

v0.3: Multiple sasquatch instances (clustered)
    → Load balancing across sasquatch instances
    → Distributed state (PostgreSQL, Redis cluster)

v0.4: Geographic distribution
    → Edge sasquatch instances
    → Content delivery, data residency
    → Inter-sasquatch communication
```

### Memory budget

For one million sessions:

| Component | Per session | 1M sessions | Notes |
|-----------|------------|-------------|-------|
| session_id | 4 bytes | 4 MB | uint32 |
| state pointer | 8 bytes | 8 MB | pointer to external store |
| worker_handle | 4 bytes | 4 MB | int |
| lifecycle | 1 byte | 1 MB | enum |
| var cache (optional) | 0–1 KB | 0–1 GB | only if needed |
| blueprint tree | 0 (shared) | 0 | reference counted |
| **Total** | **~17 bytes** | **~17 MB** | Without var cache |

17 MB for a million sessions. That's feasible. The var cache is the
only thing that grows per-session, and it's optional.

### Object store budget

For one million objects (1 MB average):

| Component | Per object | 1M objects | Notes |
|-----------|-----------|------------|-------|
| hash (SHA-256) | 32 bytes | 32 MB | Content address |
| size | 4 bytes | 4 MB | uint32 |
| URI | 256 bytes | 256 MB | Store location |
| **Total** | **~292 bytes** | **~292 MB** | Metadata only |

Actual object data stored separately (S3, filesystem).
Metadata is small, fast to query.

### Blueprint cache budget

For one thousand cached blueprints (10 KB average):

| Component | Per blueprint | 1K blueprints | Notes |
|-----------|--------------|---------------|-------|
| tree pointer | 8 bytes | 8 KB | Pointer to parsed tree |
| ref count | 4 bytes | 4 KB | uint32 |
| checksum | 32 bytes | 32 KB | SHA-256 |
| version | 4 bytes | 4 KB | uint32 |
| **Total** | **~48 bytes** | **~48 KB** | Metadata only |

Actual tree data shared (reference counted).
Cache is small, fast to query.

### Performance targets

| Metric | Target | Notes |
|--------|--------|-------|
| Session creation | < 10ms | QUIC handshake + worker assignment |
| Message latency | < 1ms | Same-machine (UDS) |
| Message latency | < 5ms | Cross-machine (QUIC) |
| Worker spawn | < 100ms | Process creation + handshake |
| Hot reload | < 1s | Worker swap without session drop |
| Blueprint parse | < 10ms | Cache hit avoids parse |
| State read | < 1ms | Redis (same-machine) |
| State read | < 5ms | PostgreSQL (cross-machine) |
| Object read | < 10ms | S3 (same-region) |
| Inter-app message | < 2ms | Same-sasquatch (internal IPC) |
| Inter-app message | < 10ms | Cross-sasquatch (QUIC) |
| Concurrent sessions | 1M+ | With proper state backend |
| Throughput | 100K msg/s | Per sasquatch instance |
| Worker utilization | 80%+ | With proper load balancing |
| Session handoff | < 100ms | Worker swap without data loss |
| Rate limit check | < 1ms | In-memory rate limit state |
| Cache hit ratio | 90%+ | With proper cache sizing |
| Hot reload downtime | 0ms | Session preserved during reload |
| State recovery | < 500ms | Load from external store |
| Object recovery | < 1s | Load from object store |
| Multi-language support | 100% | Any language with wire protocol |
| Cross-language interop | 100% | Workers talk across languages |
| Event throughput | 10K events/s | Per sasquatch instance |
| Event log throughput | 50K events/s | Per sasquatch instance |
| Event replay | < 1s | Reconstruct state from 10K events |
| Event audit | < 1ms | Append to event log |
| Audit log throughput | 100K events/s | Per sasquatch instance |
| Compliance check | < 10ms | Per event |

See `scale.md` for horizontal scaling architecture.

## Files to create

```
masque/src/sasquatch/
├── plan.md
├── Makefile
├── sasquatch.h        # Types (session, service, config, worker, state)
├── main.c             # Entry, QUIC listener, event loop
├── front_end.c        # Load balancer, session routing
├── policy.c           # Pluggable routing policy engine
├── service.c          # Service directory scan + lookup
├── session.c          # Session table, spawn, relay, cleanup
├── worker.c           # Worker process management (spawn, monitor, restart, hot reload)
├── config.c           # Config parsing (INI)
├── relay.c            # Message relay (QUIC ↔ UDS/TCP)
├── state.c            # State store interface (pluggable backend)
├── objects.c          # Object store interface (big data pointers)
├── crossapp.c         # Inter-app communication registry
├── cache.c            # Blueprint caching
├── rate_limit.c       # Rate limiting (per-client)
├── event_log.c        # Event log (append-only)
├── audit.c            # Event log audit manager
├── compliance.c       # Compliance logging manager
└── log.c              # Logging

# State backend implementations (optional)
├── state_sqlite.c     # SQLite state backend
├── state_redis.c      # Redis state backend
└── state_pg.c         # PostgreSQL state backend

# Object store implementations (optional)
├── objects_s3.c       # S3/MinIO object store
└── objects_local.c    # Local filesystem object store

# Tests
├── test_front_end.c   # Front end unit tests
├── test_worker.c      # Worker management tests
├── test_state.c       # State backend tests
├── test_objects.c     # Object store tests
├── test_cache.c       # Blueprint cache tests
├── test_crossapp.c    # Inter-app comms tests
├── test_rate_limit.c  # Rate limiting tests
├── test_event_log.c   # Event log tests
├── test_audit.c       # Audit tests
├── test_compliance.c  # Compliance tests
└── test_integration.c # Integration tests

# Documentation
├── doc/architecture.md    # Architecture overview
├── doc/api.md             # API reference
├── doc/config.md          # Configuration guide
├── doc/deployment.md      # Deployment guide
├── doc/troubleshooting.md # Troubleshooting guide
├── doc/examples.md        # Example walkthroughs
├── doc/performance.md     # Performance tuning guide
├── doc/security.md        # Security considerations
├── doc/rate_limiting.md   # Rate limiting guide
├── doc/caching.md         # Caching guide
├── doc/hot_reload.md      # Hot reload guide
├── doc/state_management.md # State management guide
├── doc/object_management.md # Object management guide
├── doc/multi_language.md  # Multi-language workers guide
├── doc/cross_language.md  # Cross-language interop guide
├── doc/event_driven.md    # Event-driven architecture guide
├── doc/event_sourcing.md  # Event sourcing guide
├── doc/event_replay.md    # Event replay guide
├── doc/audit.md           # Audit logging guide
├── doc/compliance.md      # Compliance guide
└── doc/regulatory.md      # Regulatory compliance guide

# Examples
├── examples/simple/       # Simple worker example
├── examples/stateful/     # Stateful worker example
├── examples/subsurface/   # SubSurface widget example
├── examples/interapp/     # Inter-app communication example
├── examples/multi-tenant/ # Multi-tenant example
├── examples/scaling/      # Scaling example (multiple workers)
├── examples/security/     # Security example (auth, allowlists)
├── examples/rate_limit/   # Rate limiting example
├── examples/caching/      # Caching example
├── examples/hot_reload/   # Hot reload example
├── examples/state/        # State management example
├── examples/objects/      # Object management example
├── examples/multi-lang/   # Multi-language workers example
├── examples/cross-lang/   # Cross-language interop example
├── examples/event_driven/ # Event-driven architecture example
├── examples/event_sourcing/ # Event sourcing example
├── examples/event_replay/ # Event replay example
├── examples/audit/        # Audit logging example
├── examples/compliance/   # Compliance example
└── examples/regulatory/   # Regulatory compliance example
```

## Build dependencies

### Required
- picoquic (QUIC transport, remote side)
- picotls (TLS)
- libmasque-face.so (for wire protocol types)
- libipc.a (for UDS between sasquatch and workers, local side)
- libtransport.a (for transport abstraction, flexible worker communication)
- pthread

### Optional (for state backends)
- hiredis (Redis state backend)
- libpq (PostgreSQL state backend)
- sqlite3 (SQLite state backend, default for testing)

### Optional (for object store)
- libcurl (S3/MinIO object store)
- aws-sdk-cpp (alternative S3 client)

### Shared with masqued
- libipc.a (IPC implementation)
- libtransport.a (transport abstraction)
- libmasque-face.so (wire protocol, tree parser)

### Build order
1. libipc.a (IPC library)
2. libtransport.a (transport abstraction)
3. libmasque-face.so (wire protocol)
4. libmasque-bind.so (app-side library)
5. masqued (broker)
6. sasquatch (remote server)
7. veneer (GTK3 facade)
8. rapture (Raylib facade)

### Optional state backend builds
```bash
# SQLite (default, no external deps)
make -C masque/src/sasquatch state_sqlite

# Redis (requires hiredis)
make -C masque/src/sasquatch state_redis

# PostgreSQL (requires libpq)
make -C masque/src/sasquatch state_pg
```

### Optional object store builds
```bash
# Local filesystem (default, no external deps)
make -C masque/src/sasquatch objects_local

# S3/MinIO (requires libcurl)
make -C masque/src/sasquatch objects_s3
```

### Test builds
```bash
# Run all sasquatch tests
make -C masque/src/sasquatch test

# Run specific test suite
make -C masque/src/sasquatch test_front_end
make -C masque/src/sasquatch test_worker
make -C masque/src/sasquatch test_state
make -C masque/src/sasquatch test_objects
make -C masque/src/sasquatch test_cache
make -C masque/src/sasquatch test_crossapp
make -C masque/src/sasquatch test_rate_limit
make -C masque/src/sasquatch test_event_log
make -C masque/src/sasquatch test_audit
make -C masque/src/sasquatch test_compliance
make -C masque/src/sasquatch test_integration
```

### Documentation builds
```bash
# Generate API documentation
make -C masque/src/sasquatch docs

# Generate architecture diagrams
make -C masque/src/sasquatch diagrams
```

### Example builds
```bash
# Build simple worker example
make -C masque/src/sasquatch/examples/simple

# Build stateful worker example
make -C masque/src/sasquatch/examples/stateful

# Build SubSurface example
make -C masque/src/sasquatch/examples/subsurface

# Build inter-app comms example
make -C masque/src/sasquatch/examples/interapp

# Build multi-tenant example
make -C masque/src/sasquatch/examples/multi-tenant

# Build scaling example
make -C masque/src/sasquatch/examples/scaling

# Build security example
make -C masque/src/sasquatch/examples/security

# Build rate limiting example
make -C masque/src/sasquatch/examples/rate_limit

# Build caching example
make -C masque/src/sasquatch/examples/caching

# Build hot reload example
make -C masque/src/sasquatch/examples/hot_reload

# Build state management example
make -C masque/src/sasquatch/examples/state

# Build object management example
make -C masque/src/sasquatch/examples/objects

# Build multi-language workers example
make -C masque/src/sasquatch/examples/multi-lang

# Build cross-language interop example
make -C masque/src/sasquatch/examples/cross-lang

# Build event-driven architecture example
make -C masque/src/sasquatch/examples/event_driven

# Build event sourcing example
make -C masque/src/sasquatch/examples/event_sourcing

# Build event replay example
make -C masque/src/sasquatch/examples/event_replay

# Build audit logging example
make -C masque/src/sasquatch/examples/audit

# Build compliance example
make -C masque/src/sasquatch/examples/compliance

# Build regulatory compliance example
make -C masque/src/sasquatch/examples/regulatory
```

## What needs to change in masqued

masqued needs a proxy path: when it sees a `masque://` URI, it
connects to the remote sasquatch via QUIC and proxies the session.

### For sasquatch integration
- `com/uri.h` — **new** — URI parser for `masque://`
- `masqued/session.c` — add `session_connect_remote()` path
- `masqued/masqued.c` — handle `--connect masque://` flag

### For inter-app comms
- `com/wire.h` — add MSG_CROSSAPP_* opcodes (80-83)
- `bind/bind.h` — add cross-app API
- `bind/bind.c` — implement cross-app server and client
- `masqued/session/crossapp.c` — **new** — cross-app registry

### For SubSurface widget
- `spec/Widgets.d/W0036-SubSurface.spec` — widget definition
- `spec/properties.d/P0066-app.spec` — app name property
- `spec/properties.d/P0067-visible.spec` — visibility property
- `facades/veneer/widget.c` — add `w_surface()` function
- `facades/veneer/main.c` — add `on_embed()` callback

### For state management
- `masqued/state/state.h` — **new** — state store interface
- `masqued/state/state_sqlite.c` — **new** — SQLite backend
- `masqued/state/state_redis.c` — **new** — Redis backend (optional)

### For object store
- `masqued/objects/objects.h` — **new** — object store interface
- `masqued/objects/objects_local.c` — **new** — local filesystem backend
- `masqued/objects/objects_s3.c` — **new** — S3 backend (optional)

See `inter_app_comms.md` for the full inter-app communication design.
See `subsurface.md` for the SubSurface widget design.

## What needs to change in facades

### For sasquatch integration
For direct mode (later), facades need a `--connect` flag:
- `--masqued-socket <uri>` — connect to local masqued (existing)
- `--connect masque://user@host:port/service` — connect to remote sasquatch (new)

### For SubSurface widget
- `widget.c` — add `w_surface()` function for SubSurface widget
- `main.c` — add `on_embed()` callback for embedded app trees

### For inter-app comms
- Handle MSG_CROSSAPP_* messages from other apps
- Support cross-app var reads/writes via logic API

### For state management
- Handle state persistence via masqued's state store
- Support checkpoint/restart with state recovery
- Support var cache replay on reconnect

### For object store
- Handle big data objects via masqued's object store
- Support content-addressed storage (SHA-256 hashes)
- Support object references in var values

See `subsurface.md` for the SubSurface widget design.
See `inter_app_comms.md` for the full inter-app communication design.

For v0.1 (relay mode), only SubSurface changes are needed.

## v0.1 scope

- Heavy mode only (one worker per client)
- Directory-based service discovery
- Session relay (QUIC ↔ UDS/TCP)
- Worker spawn + cleanup
- Basic config parsing
- Pluggable routing policy (round-robin)
- Pluggable state backend (SQLite for testing)
- Pluggable object store (local filesystem for testing)
- Inter-app comms (MSG_CROSSAPP_* opcodes)
- SubSurface widget support
- Worker hot reload
- Blueprint caching (in-memory, reference counted)
- No auth (PSK only), no rate limiting, no admin API

## Actor Model Considerations

sasquatch benefits from actor-model thinking:

- **Isolation** — workers are separate processes, crash one, others survive
- **Hot reload** — swap worker code without dropping sessions
- **Supervision** — sasquatch monitors workers, restarts on crash
- **Location transparency** — same wire protocol local and remote
- **Message passing** — workers communicate via wire protocol

But sasquatch doesn't need full Erlang-style:
- No lightweight processes (workers are OS processes)
- No per-actor message queues (front end handles routing)
- No distributed Erlang (sasquatch is the distribution layer)
- No per-process GC (OS manages worker memory)

The actor model is a design guide, not a runtime requirement.
The front end is the "VM" that routes messages between "processes" (workers).

### Erlang mapping

| Erlang concept | sasquatch equivalent |
|----------------|----------------------|
| Process | Worker binary |
| Message | Wire protocol message |
| Mailbox | Worker's IPC connection |
| Supervisor | sasquatch worker manager |
| GenServer | Worker with state management |
| OTP application | Service directory |
| Node | sasquatch instance |
| Distribution layer | QUIC transport |
| ETS (shared table) | External state store (Redis, etc.) |
| Mnesia (distributed DB) | PostgreSQL cluster |
| Hot code loading | Worker hot reload |
| Supervisor tree | Worker restart strategies |
| Application controller | Service lifecycle manager |
| Resource server | Object store manager |
| Pub/Sub | Inter-app communication (MSG_CROSSAPP_*) |
| GenEvent | Signal routing (MSG_CROSSAPP_SIGNAL) |
| Timer | Worker heartbeat, session timeout |
| Logger | Structured logging (JSON) |
| Config | INI-based configuration |
| Release | Service directory + config |
| Code server | Blueprint cache |
| Dist protocol | QUIC transport layer |
| Rate limiter | Per-client rate limiting |
| ETS cache | Blueprint cache (in-memory) |
| Hot code server | Worker hot reload manager |
| State server | External state store manager |
| Object server | External object store manager |
| Multi-language VM | Worker binaries in any language |
| Cross-language interop | Wire protocol bridging |
| Event server | Event-driven worker routing |
| Event log | Append-only event store |
| Event replay | Event log replay manager |
| Audit server | Event log audit manager |
| Audit log | Immutable audit trail |
| Compliance server | Compliance logging manager |

## Verification

```bash
# 1. Create a service
mkdir -p ~sasquatch/services/test
cat > ~sasquatch/services/test/config << 'EOF'
[service]
mode = heavy
app = /path/to/test-app
timeout = 10
routing = round-robin
EOF

# 2. Start sasquatch
sasquatch --config /etc/sasquatch/config

# 3. Connect with facade (via masqued proxy)
rapture --masqued-socket /path/to/masqued.sock --session-id 1

# 4. Verify: widget tree appears, signals work

# 5. Test worker hot reload
# Modify service config, sasquatch restarts worker

# 6. Test state persistence
# Kill and restart sasquatch, session state survives

# 7. Test pluggable routing
# Add multiple workers, verify load balancing

# 8. Test inter-app comms
# Two apps establish cross-app connection via sasquatch

# 9. Test SubSurface
# Parent app embeds child app's UI via SubSurface widget

# 10. Test worker management
# Kill a worker, verify sasquatch restarts it

# 11. Test state backend
# Switch from SQLite to Redis, verify sessions persist

# 12. Test object store
# Store large object, verify deduplication

# 13. Test blueprint caching
# Request same blueprint twice, verify cache hit

# 14. Test blueprint caching performance
# Measure parse time with and without cache
```
