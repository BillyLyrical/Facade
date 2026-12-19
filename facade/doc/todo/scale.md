# Scale — Millions of Sessions

> Status: PARKED — Committee discussion. No named consumer, no timeline.
> Do not implement from this doc. Ideas preserved for when scale becomes real.
> Date: 2026-07-13 (parked)
> Related: `session_model.md`, `browsing.md`, `../doc/network.md`

## The problem

HTTP servers are stateless. Any request goes to any server. Add servers,
get more capacity. Facade apps are stateful. Each session has vars,
signals, a widget tree. The app process holds the state. You can't
just add servers.

For `face://` to work at web scale, the model needs to support
millions of independent sessions on one service. Not millions of
connections to one app — millions of independent app engines, each
serving one user, running in one process or across a cluster.

## The insight

The app process is two things:
1. **Message handler** — receives signals, produces var updates
2. **State store** — holds per-surface state (vars, history, etc.)

If we separate these, the handler becomes stateless. It's a pure
function: `signal + state → var_updates + new_state`. The state lives
outside the process. The handler can run anywhere, scale horizontally.

```
Current model:
  App process = handler + state (tightly coupled, one process per user)

Scaled model:
  App process = handler only (stateless, shared across users)
  State store = external (Redis, SQLite, in-memory, whatever)
```

## Protocol-level decisions

### surface_id: uint16 → uint32

Current wire protocol:

```
[uint8 msg_type] [uint16 surface_id] [payload...]
```

uint16 = 65,535 surfaces max. This is the hard ceiling.

Change to:

```
[uint8 msg_type] [uint32 surface_id] [payload...]
```

uint32 = 4 billion surfaces. Header grows from 3 to 5 bytes.
Negligible cost, removes the ceiling.

This is a breaking protocol change. Do it before v1, not after.

### Message batching

Currently each var update is a separate send. For millions of surfaces,
that's millions of syscalls per update cycle.

Batch multiple messages in one send:

```
[uint32 batch_len]
  [uint8 msg_type] [uint32 surface_id] [payload...]
  [uint8 msg_type] [uint32 surface_id] [payload...]
  [uint8 msg_type] [uint32 surface_id] [payload...]
```

The app sends one batch. The broker fans out. One syscall instead of N.

### Shared blueprints

Millions of surfaces with the same blueprint. Currently each surface
gets a copy of the tree. That's millions of copies of the same 10KB
tree = 10GB of RAM.

Instead: one parsed tree in memory, reference counted. Each surface
points to it. When the blueprint changes, increment the version,
allocate a new tree, decrement the old one.

```c
struct facade_blueprint {
    FacadeTree *tree;
    uint32_t version;
    uint32_t ref_count;
    char checksum[65];
};
```

Millions of surfaces × one pointer = a few MB, not GB.

### Lazy surface allocation

Currently `REGISTER` creates a surface immediately. For millions of
potential users but thousands active at once, that's wasteful.

Instead: `REGISTER` registers a service. A surface is created when
the first message arrives from a face. Lazy allocation.

```
App → REGISTER("lights")     → OK (service registered, no surface yet)
... user connects ...
Broker → NEW_SURFACE(surface_id=1) → App creates state for surface 1
... user disconnects ...
Broker → CLOSE_SURFACE(1)    → App can release state (or keep it cached)
```

The app's state store handles the lifecycle. Surface exists only while
active.

### Var ID table

Every var update carries the var name as a string. For "count" that's
5 bytes per message. At millions of messages per second, that's MB/s
of var names.

Register var names once, get numeric IDs:

```
App → VAR_REGISTER("count", "status", "temperature") → IDs [1, 2, 3]
... then ...
App → VAR_UPDATE(id=1, value=42)  // 1 byte instead of 5+string
```

The broker and face maintain the name↔ID mapping. One-time cost
per connection. Ongoing savings at scale.

### Pub/sub var updates

One app, millions of surfaces. A "status" var changes. Currently:
app sends one update, broker copies to N surfaces. That's N sends.

With pub/sub: surfaces subscribe to var channels. App publishes once.
Broker delivers to subscribers.

```
Surface 1 → SUBSCRIBE("status", "temperature")
Surface 2 → SUBSCRIBE("status")
Surface 3 → SUBSCRIBE("temperature")

App → PUBLISH("status", "ok") → broker delivers to surfaces 1, 2
App → PUBLISH("temperature", 22.5) → broker delivers to surfaces 1, 3
```

One publish, K deliveries (where K = subscribers for that var). Much
better than N sends for N surfaces.

## Per-session state

Each session is its own world. Its vars, its history, its context.
No sharing, no coupling between sessions. The handler is the same
code, but the state is independent per session.

```
Session 1: vars={count: 5, name: "Alice"}   state={step: 3}
Session 2: vars={count: 0, name: "Bob"}     state={step: 1}
Session 3: vars={count: 42, name: "Eve"}    state={step: 7}
```

Same handler, different state. The handler doesn't know about other
sessions. It's a pure function:

```c
handler(surface_id=1, signal="click", state={step:3})
  → var_updates={count: 6}, new_state={step:4}
```

### What the developer defines

The developer defines two things:

1. **State struct** — what data lives per-surface
2. **Handler** — what to do when a signal arrives

```c
typedef struct {
    int step;
    char user_name[64];
    float temperature;
} app_state_t;
```

That's the whole data model. The framework manages the lifecycle.

### What the framework manages

```
Signal arrives from surface 42
  → load state for surface 42 from store
  → call handler(surface_id=42, signal, state)
  → handler returns var_updates + new_state
  → save new_state to store
  → send var_updates to face
```

The developer never touches I/O, connection management, serialization,
or routing. They write a function that takes state and returns updates.

### State lifecycle

```
User connects
  → broker creates surface
  → app loads state (or creates default)
  → handler processes signals
  → state saved after each signal

User disconnects
  → surface goes IDLE
  → state stays in store (fast reconnect)

Timeout or explicit close
  → surface goes CLOSED
  → state released from store

User reconnects
  → surface goes ACTIVE
  → state loaded from store
  → handler resumes where it left off
```

State survives disconnects. The user closes their laptop, comes back
an hour later, picks up exactly where they left off. The handler
doesn't know the user was gone.

### State store backends

The developer picks a store. The handler doesn't care which.

| Store | Latency | Persistence | Multi-process | Use case |
|-------|---------|-------------|---------------|----------|
| In-process array | ~0 | No | No | Development, testing |
| In-process hash map | ~0 | No | No | Single-process apps |
| Shared memory | ~0 | No | Yes | Multi-process on same machine |
| Redis | ~1ms | Optional | Yes | Production, clustered |
| SQLite | ~1ms | Yes | No | Single-machine, persistent |
| Postgres | ~5ms | Yes | Yes | Distributed, queryable |

The store interface:

```c
typedef struct {
    void *(*open)(uint32_t surface_id);              // load or create
    void  (*save)(uint32_t surface_id, void *state);  // persist
    void  (*close)(uint32_t surface_id);              // release
} facade_state_store_t;
```

The developer implements this interface for their chosen backend.
Or uses the built-in in-process store for simple cases.

### What state enables

Because state is per-surface, serializable, and independent:

- **Checkpoint** — snapshot all state to disk, survive restarts
- **Migrate** — move a session between app engines by serializing state
- **Replay** — reconstruct state from a log of signals
- **Share** — read-only access for monitoring without blocking the handler
- **Scale** — any engine handles any session, state is loaded on demand
- **Test** — feed signals into handler, check state, no I/O needed

## Relay mesh — torrent-like propagation

For millions of users across many networks, a single broker can't
handle all traffic. The solution: brokers form a relay mesh. Var
updates propagate through the mesh like torrents propagate chunks.

### The mesh

```
                    ┌──────────┐
                    │  App     │
                    │ (origin) │
                    └────┬─────┘
                         │ publish var("temp", 22)
                         ▼
                    ┌──────────┐
                    │ Broker A │  (origin broker)
                    └──┬───┬───┘
                       │   │
              ┌────────┘   └────────┐
              ▼                     ▼
         ┌──────────┐          ┌──────────┐
         │ Broker B │          │ Broker C │  (edge proxies)
         └────┬─────┘          └──┬───┬───┘
              │                   │   │
              ▼                   ▼   ▼
         ┌────────┐          ┌────────┐ ┌────────┐
         │Face A│          │Face B│ │Face C│
         └────────┘          └────────┘ └────────┘
```

Each broker in the mesh:
- Subscribes to services it hosts
- Relays var updates to neighbors that are also subscribed
- Caches state for fast reconnect
- Can serve as origin (has the app) or edge (just relays)

The app publishes once. The mesh delivers to all faces.

### How it differs from simple relay

| Simple relay | Relay mesh |
|-------------|------------|
| Forward everything | Forward only subscribed vars |
| Two ends (app ↔ face) | N peers |
| Single path | Multiple paths, redundancy |
| Static config | Peer discovery |
| One broker does all work | Work distributed across mesh |

### Peer discovery

How do brokers find each other?

**Static config:** Each broker lists its neighbors.

```ini
[peers]
neighbor = quic://broker-b.example.com:4433
neighbor = quic://broker-c.example.com:4433
```

**DNS SRV:** `facade._udp.example.com` advertises broker endpoints.

**mDNS:** Home/office networks — brokers broadcast presence.

**Gossip protocol:** Brokers exchange peer lists. New brokers join
by knowing one existing peer. The mesh self-organizes.

### Routing

Each var update carries a service name and var name. The mesh routes
by service:

```
Broker A receives: service="lights", var="temp", value=22
  → has local faces subscribed to "lights"? deliver to them
  → has peer brokers subscribed to "lights"? relay to them
  → peer brokers do the same
```

No central routing table. Each broker knows its local faces and
its peer neighbors. Messages propagate along subscribed paths.

### Redundancy

If a broker dies, the mesh routes around it. Faces connected to
the dead broker reconnect to another broker in the mesh. State is
replicated (each broker caches the last-known var values for its
faces).

```
Broker B dies:
  Face A → reconnects to Broker C
  Broker C has cached state for Face A's service
  Face A gets current state immediately
```

### The torrent analogy

| Torrent | Facade relay mesh |
|---------|-------------------|
| File chunks | Var updates |
| Peers | Brokers |
| Tracker / DHT | Peer discovery |
| Seeders (have full file) | Origin brokers (have the app) |
| Leechers (downloading) | Edge brokers (relaying to faces) |
| Piece selection | Var subscription |
| Choking / unchoking | Rate limiting |

The key insight from torrents: content propagates through the network
without any single node handling all traffic. Each node contributes
bandwidth. The more nodes, the more capacity.

### Edge brokers

An edge broker is a facaded instance that:
- Has no local apps
- Relays var updates from the mesh to its local faces
- Caches state for fast reconnect
- Can serve static blueprints without the origin

Edge brokers are cheap to deploy. A Raspberry Pi in a home. A VM in
a cloud region. A container in a cluster. Each one brings faces
closer to users.

```
Home network:
  Edge broker (Raspberry Pi)
  ├── Phone (veneer)
  ├── Tablet (veneer)
  └── Wall panel (waxeye)
  All connected to the mesh via the edge broker.
  Var updates propagate from origin through the mesh to the edge.
```

### Bandwidth savings

Without mesh: app publishes to N faces through one broker.
One broker handles N × message_size bandwidth.

With mesh: app publishes to K peer brokers. Each peer relays to
its local faces. Total bandwidth is distributed.

```
10,000 faces, 100 bytes per var update

No mesh: 1 broker × 10,000 × 100 = 1 MB per update
Mesh (100 brokers): 100 faces each × 100 = 10 KB per broker per update
```

The mesh scales horizontally. Add brokers, get more capacity.

### Protocol support

The wire protocol already supports this. Var updates are opaque
messages with a surface_id header. The mesh doesn't parse the
payload — it routes by service name and subscription.

The only protocol addition: a subscription message between brokers.

```
Broker B → Broker A: SUBSCRIBE(service="lights")
Broker A → Broker B: var updates for "lights" service
Broker B → Broker A: UNSUBSCRIBE(service="lights")
```

Brokers subscribe to services they host. When a face connects to
Broker B requesting "lights", Broker B subscribes to "lights" from
its peers. When the last face for "lights" disconnects, Broker B
unsubscribes.

## High-level scaling patterns

### Geographic distribution

Edge brokers in every region. Users connect to the nearest one.
Blueprints cached at the edge. State replicated from origin.

```
Origin (Virginia)          Edge (Tokyo)          Edge (London)
┌──────────────┐          ┌──────────────┐      ┌──────────────┐
│ App + state  │←─repl──→│ Cache + relay │      │ Cache + relay │
│              │          │              │      │              │
│ User A       │          │ User B       │      │ User C       │
└──────────────┘          └──────────────┘      └──────────────┘
  2ms (local)               2ms (local)           2ms (local)
                            150ms (origin)         80ms (origin)
```

Users get 2ms latency to their edge broker. Var updates propagate
from origin to edges. Edges serve faces locally.

Blueprints are static — cache them at the edge permanently. State
is dynamic — replicate on change. Most services are read-heavy
(user views state, rarely changes it). Edges serve reads instantly.
Writes propagate to origin, then fan out to edges.

### Sharding

Partition users across broker clusters. User hash → shard → cluster.

```
User hash % N = shard ID

Shard 0: users 0, N, 2N, 3N, ...
Shard 1: users 1, N+1, 2N+1, ...
Shard 2: users 2, N+2, 2N+2, ...
```

Each shard is an independent broker cluster. No cross-shard
communication needed for most services. Each shard handles its
own users, its own state, its own faces.

Horizontal scaling: add shards, get more capacity. No coordination
between shards. No shared state. No distributed consensus.

For services that need cross-shard data (shared dashboards, chat),
a thin coordination layer sits above the shards. But most services
are per-user — sharding just works.

### Event sourcing

Store every signal as an immutable event log. State is derived from
the log, not stored directly.

```
Event log for surface 42:
  1. signal("set_name", "Alice")
  2. signal("increment")
  3. signal("increment")
  4. signal("set_temp", 22.5)

Derived state:
  name = "Alice", count = 2, temp = 22.5
```

To reconstruct state, replay the log. To undo, replay without the
last event. To debug, inspect the log. To audit, the log IS the
audit trail.

Event sourcing enables:
- **Crash recovery** — replay log from last checkpoint
- **Time travel** — reconstruct state at any point in time
- **Audit** — every action is recorded
- **Replay** — test handler by replaying real signal sequences
- **Migration** — change handler code, replay log to get new state

The event log is append-only. Fast writes. Can be compacted
periodically (snapshot + log tail).

### CQRS (Command Query Responsibility Segregation)

Separate read and write paths. Most traffic is reads (user viewing
state). Writes are rare (user clicking buttons).

```
Read path (fast, many replicas):
  Face → read broker → var cache → response

Write path (authoritative, one origin):
  Face → write broker → handler → state store → publish update
```

Read brokers serve var queries from cache. No handler invocation.
No state mutation. Fast, scalable, replicated.

Write broker processes signals through the handler. Updates state.
Publishes var updates to read brokers.

The read path can be replicated infinitely. The write path is
serialized per-surface (one writer at a time). This matches the
access pattern: many readers, few writers.

### Delta updates

Send only what changed, not full values.

```
Full:    var("user_list", "Alice,Bob,Charlie,Dave,Eve")  // 40 bytes
Delta:   var_delta("user_list", "+Frank")                 // 10 bytes
```

For compound values (lists, structs, maps), deltas are much smaller.
Especially valuable over slow links (Bluetooth, satellite, congested
networks).

The protocol supports this naturally: the handler returns the delta,
the framework sends it. The face applies the delta to its local
copy.

Deltas also enable optimistic updates: the face applies the delta
immediately (instant UI feedback), then confirms when the server
acknowledges. Like how modern web frameworks handle mutations.

### Hot/cold session separation

Active sessions live in memory (fast). Idle sessions live on disk
or Redis (cheap).

```
Active (in memory):   10K sessions × 17 bytes  = 170 KB
Idle (on disk):       990K sessions × 1 KB     = 990 MB
Total:                1M sessions
```

On reconnect, load from cold storage. Small latency hit (1ms Redis,
10ms disk) but the session was idle anyway — the user won't notice.

The lifecycle state machine drives this:

```
ACTIVE  → user disconnects → IDLE (move to cold storage)
IDLE    → timeout → CLOSED (release from cold storage)
IDLE    → user reconnects → ACTIVE (load from cold storage)
```

Cold storage can be anything: Redis, SQLite, files, S3. The handler
doesn't know or care.

### Session affinity

Route a user to the same broker every time. State stays warm in
memory. No cold-start on reconnect.

```
User A → always connects to Broker 2
User B → always connects to Broker 1
User C → always connects to Broker 2
```

Affinity is determined by user hash. If the broker dies, the user
fails over to another broker (cold start, load from storage).

Affinity maximizes cache hits. The broker keeps the user's state
in memory between sessions. Reconnect is instant — no storage
lookup, no deserialization.

Combined with hot/cold separation: affinity keeps sessions hot,
cold storage is the safety net.

### Background processing

Offload expensive work to background workers. The broker doesn't
block on blueprint parsing, i18n translation, tree validation,
or checksum computation.

```
Signal arrives
  → broker dispatches to handler (fast, in-process)
  → handler returns var updates (fast)

Blueprint requested
  → broker dispatches to worker pool (slow, background)
  → worker parses, validates, translates
  → worker returns tree to broker
  → broker caches tree, delivers to face
```

Workers can be scaled independently. More blueprint requests = more
workers. Handler traffic doesn't compete with blueprint processing.

The broker stays responsive. Long operations never block the event
loop.

### Compression

Compress messages on the wire. Blueprints compress well (repetitive
structure). Var updates compress less (small, unique) but batch
compresses well.

```
Uncompressed batch: 100 var updates × 50 bytes = 5 KB
Compressed batch:   ~500 bytes (10:1 ratio for structured data)
```

Especially valuable for:
- Initial blueprint delivery (10KB → 1KB)
- Slow links (Bluetooth, satellite)
- High connection counts (save bandwidth across the mesh)

The protocol supports this: add a compression flag to the batch
header. Transparent to the handler and face.

## Broker-level decisions

### Indexed array dispatch

Since we reuse dead slots, IDs are dense and bounded by maximum
concurrent sessions. surface_id IS the array index. No hash table,
no linear scan, no lookup at all.

```c
// O(1) direct index — fastest possible dispatch
facade_surface_t *s = &m->surfaces[surface_id];
```

Same for sessions and face connections. All routing is direct array
access. Cache-friendly, branchless, one memory read.

The array size equals max concurrent surfaces, not total historical.
Millions of users over time, thousands active at once = small array.

Same for face_handle → surface lookup.

### Surface lifecycle state machine

For millions of surfaces, the lifecycle needs to be precise:

```
            REGISTER
               │
               ▼
         ┌──────────┐
         │ RESERVED  │  Service registered, no surface yet
         └────┬─────┘
              │ user connects
              ▼
         ┌──────────┐
         │ CREATING  │  Surface being set up
         └────┬─────┘
              │ NEW_SURFACE sent
              ▼
         ┌──────────┐
         │ ACTIVE    │  Surface running, user connected
         └────┬─────┘
              │ user disconnects
              ▼
         ┌──────────┐
         │ IDLE      │  Surface exists, user gone, state cached
         └────┬─────┘
              │ timeout or explicit close
              ▼
         ┌──────────┐
         │ CLOSED    │  Surface destroyed, state released
         └──────────┘
```

IDLE surfaces keep their state for fast reconnect. CLOSED surfaces
release everything. The timeout is configurable per-service.

### Connection multiplexing

For millions of remote users, each with their own QUIC connection,
the kernel runs out of file descriptors and ephemeral ports.

Solution: multiplex multiple sessions over one QUIC connection.

```
User A ──┐
User B ──┤── QUIC connection 1 ──→ facaded
User C ──┘
```

QUIC already supports multiplexing (streams). Each stream carries one
session's messages. One QUIC connection, thousands of streams.

This requires a session ID in the QUIC stream header, so the broker
can demux.

## Memory budget

For one million surfaces:

| Component | Per surface | 1M surfaces | Notes |
|-----------|------------|-------------|-------|
| surface_id | 4 bytes | 4 MB | uint32 |
| state pointer | 8 bytes | 8 MB | pointer to external store |
| face_handle | 4 bytes | 4 MB | int |
| lifecycle | 1 byte | 1 MB | enum |
| var cache (optional) | 0–1 KB | 0–1 GB | only if needed |
| blueprint tree | 0 (shared) | 0 | reference counted |
| **Total** | **~17 bytes** | **~17 MB** | Without var cache |

17 MB for a million surfaces. That's feasible. The var cache is the
only thing that grows per-surface, and it's optional.

## What needs to change

| Change | Impact | Phase |
|--------|--------|-------|
| surface_id → uint32 in wire protocol | Removes 65K ceiling | Before v1 |
| Message batching | 10-100x fewer syscalls | v1 |
| Shared blueprints | 1000x memory savings | v1 |
| Lazy surface allocation | Only pay for active users | v1 |
| Indexed array dispatch | O(1) routing, no hash, no scan | v1 |
| Var ID table | Compact wire format | v2 |
| Pub/sub var updates | Efficient fan-out | v2 |
| External state store API | Handler pattern | v2 |
| Connection multiplexing | Millions of remote users | v2 |
| Handler pattern documentation | Dev guidance | v1 |

## The developer experience

### Level 1: Hello world (single surface, no state)

The simplest possible app. One surface, no per-surface state.
The developer writes callbacks, like today.

```c
#include <facade/bind.h>

static void on_increment(facade_bind_t *b, const char *name,
                         uint8_t type, const void *val,
                         uint16_t val_len, void *ud) {
    static int count = 0;
    count++;
    facade_bind_send_var_int(b, "count", count);
}

int main(void) {
    facade_bind_t *b = facade_bind_connect("unix://...");
    facade_bind_hello(b, "counter", 0);
    facade_bind_register(b, "counter");
    facade_bind_on_signal(b, "increment", on_increment, NULL);

    while (facade_bind_poll(b, 100) >= 0) {}
    facade_bind_disconnect(b);
}
```

This works today. No changes needed. Good for local apps, single-user.

### Level 2: Multi-surface with per-surface state

Multiple surfaces, each with its own state. The developer defines a
state struct and a handler. The framework manages the rest.

```c
#include <facade/bind.h>

/* State per surface */
typedef struct {
    int count;
    char label[64];
} counter_state_t;

/* Handler: pure function, no I/O */
static void handle_signal(facade_signal_ctx_t *ctx) {
    counter_state_t *st = ctx->state;

    if (strcmp(ctx->name, "increment") == 0) {
        st->count++;
        facade_ctx_var_int(ctx, "count", st->count);
    } else if (strcmp(ctx->name, "reset") == 0) {
        st->count = 0;
        facade_ctx_var_int(ctx, "count", 0);
    } else if (strcmp(ctx->name, "set_label") == 0) {
        strncpy(st->label, ctx->val_str, sizeof(st->label) - 1);
        facade_ctx_var_string(ctx, "label", st->label);
    }
}

/* Default state for new surfaces */
static void init_state(counter_state_t *st) {
    st->count = 0;
    strcpy(st->label, "Counter");
}

int main(void) {
    facade_app_t *app = facade_app_create("unix://...");
    facade_app_register(app, "counter");

    facade_app_handler(app, handle_signal);
    facade_app_state_size(app, sizeof(counter_state_t));
    facade_app_state_init(app, (facade_state_init_fn)init_state);

    facade_app_run(app);  /* event loop, never returns */
}
```

The developer writes:
1. A state struct
2. A handler function
3. An init function for default state

The framework:
1. Connects to facaded
2. Creates surfaces on demand
3. Allocates and initializes state for each surface
4. Calls the handler when signals arrive
5. Saves state after each handler call
6. Sends var updates to the face

The developer never sees a socket, a poll loop, or a serialization format.

### Level 3: External state store

Same handler, but state lives in Redis (or SQLite, or whatever).

```c
#include <facade/bind.h>
#include <hiredis/hiredis.h>

/* State is loaded from Redis, not in-process */
typedef struct {
    int count;
    char label[64];
} counter_state_t;

/* Handler is identical to Level 2 — no changes */
static void handle_signal(facade_signal_ctx_t *ctx) {
    counter_state_t *st = ctx->state;
    if (strcmp(ctx->name, "increment") == 0) {
        st->count++;
        facade_ctx_var_int(ctx, "count", st->count);
    }
}

/* Redis store implementation */
static void *redis_open(redisContext *r, uint32_t surface_id) {
    counter_state_t *st = calloc(1, sizeof(*st));
    redisReply *reply = redisCommand(r, "GET counter:%u", surface_id);
    if (reply && reply->type == REDIS_REPLY_STRING)
        memcpy(st, reply->str, sizeof(*st));
    else
        st->count = 0;  /* default */
    freeReplyObject(reply);
    return st;
}

static void redis_save(redisContext *r, uint32_t surface_id, void *state) {
    redisCommand(r, "SET counter:%u %b", surface_id, state, sizeof(counter_state_t));
}

int main(void) {
    redisContext *r = redisConnect("127.0.0.1", 6379);

    facade_app_t *app = facade_app_create("unix://...");
    facade_app_register(app, "counter");
    facade_app_handler(app, handle_signal);
    facade_app_state_size(app, sizeof(counter_state_t));

    facade_state_store_t store = {
        .open  = (void *(*)(uint32_t))redis_open,
        .save  = (void (*)(uint32_t, void *))redis_save,
        .close = NULL,
    };
    facade_app_store(app, &store, r);

    facade_app_run(app);
}
```

Same handler. Different store. State survives app restarts. Multiple
app processes can serve the same service (shared Redis).

### Level 4: App engine (clustered)

Multiple app processes, load-balanced by the broker. State in shared
store. Any process handles any surface.

```c
/* Same code as Level 3. No changes. */
/* Run N copies: */
/*   ./counter & */
/*   ./counter & */
/*   ./counter & */
/* Broker load-balances surfaces across them. */
```

The developer writes the same code. The deployment changes:
one process for development, N processes for production.

### Level 5: Custom state store (your own backend)

Implement the store interface for any backend.

```c
/* PostgreSQL store */
static void *pg_open(PGconn *conn, uint32_t surface_id) {
    PGresult *res = PQexecParams(conn,
        "SELECT state FROM surfaces WHERE id=$1",
        1, NULL, (const char[]){surface_id}, NULL, NULL, 0, 0);
    counter_state_t *st = calloc(1, sizeof(*st));
    if (PQntuples(res) > 0)
        memcpy(st, PQgetvalue(res, 0, 0), sizeof(*st));
    PQclear(res);
    return st;
}

static void pg_save(PGconn *conn, uint32_t surface_id, void *state) {
    PQexecParams(conn,
        "INSERT INTO surfaces(id,state) VALUES($1,$2) "
        "ON CONFLICT(id) DO UPDATE SET state=$2",
        2, NULL, (const char[]){surface_id, state}, NULL, NULL, 0, 0);
}
```

The store interface is 3 functions. Implement them for any backend.
The handler doesn't change.

### What the developer NEVER does

- Manage socket connections
- Write poll loops
- Serialize/deserialize state
- Route messages by surface_id
- Allocate/deallocate surfaces
- Handle reconnection
- Batch var updates
- Share blueprints
- Manage memory for the wire protocol

The developer writes:
1. A state struct (what data lives per-surface)
2. A handler (what to do when signals arrive)
3. Optionally: a store implementation (where state lives)

That's it. The framework handles everything else.

### Testing

The handler is a pure function. Test it without facaded:

```c
void test_increment(void) {
    counter_state_t state = { .count = 0 };
    facade_signal_ctx_t ctx = {
        .name = "increment",
        .state = &state,
    };
    handle_signal(&ctx);
    assert(state.count == 1);
    assert(ctx.var_updates[0].intval == 1);
}
```

No sockets. No poll loops. No I/O. Just feed signals, check state.
