# Inter-App Communication

> Status: Design exploration (speculative, not ready to implement)
> Date: 2026-07-15
> Related: `subsurface.md`, `sasquatch.md`, `scale.md`, `proxy.md`

## Overview

Inter-app communication enables apps to talk to each other through
masqued-brokered connections. This is an independent feature that
enables multiple use cases:

- **SubSurface** — embed another app's UI inside your window
- **Service apps** — file picker, clipboard, notifications
- **Admin monitoring** — groucho monitors other apps
- **App collaboration** — shared state between apps

## Two-Tier Model

```
masqued (local agent)
    - Simple, single machine
    - Event loop + worker pools
    - Inter-app comms is nice-to-have
    - Blueprint/style hot reload
    - For local apps that display windows

sasquatch (remote server)
    - Scalable, multi-user
    - Front end + backend workers
    - Worker management, hot reload
    - Language-agnostic workers
    - Pluggable policy engine
```

masqued stays simple. sasquatch scales. They share the wire protocol
but can diverge in implementation. One pioneers, the other adopts later.

## Design Decisions

### Pattern: Relay first, pub/sub later

Start with point-to-point relay through masqued. Design for pub/sub
topic expansion later. All use cases (SubSurface, services, monitoring).

### Architecture: Brokered direct (like app↔face)

```
App A → masqued: "I want to talk to App B"
    → masqued checks allowlist
    → masqued brokers: gives App A connection info for App B
    → App A connects directly to App B's bind library
    → They exchange MSG_CROSSAPP_* messages
```

masqued brokers the initial connection, then apps talk directly.
Matches the existing app↔face pattern.

### Addressing: By app name and session ID

App A can address App B by name (`"fonzie"`) or by session ID.
Name-based for human readability, ID-based for runtime precision.

### Security: Allowlist + local rules

masqued enforces a per-app allowlist (configurable via groucho).
Each app also has local rules controlling what vars are exposed/accepted.

### Discovery: Registry query

App A queries masqued: "who can I talk to?"
masqued returns list of available apps that accept cross-app connections.

### Data flow: Opaque, open for hybrid

Cross-app communication is opaque by default. Apps communicate
through masqued's normal signal mechanism. Architecture should be
open to future hybrid mode (namespaced var exposure) without breaking
the opaque model.

### Concurrency: Event loop + worker pools

masqued uses a single-threaded event loop with worker pools for
heavy tasks (blueprint parsing, i18n, etc.). This matches the
current architecture and is proven.

## Lifecycle

### Connection Setup

1. App A queries masqued for available cross-app targets
2. App A requests connection to App B
3. masqued checks allowlist
4. masqued notifies App B: "App A wants to talk to you"
5. App B's bind library starts listening for cross-app connections
6. App B declares exposed/accepted vars via logic API
7. masqued sends App B's connection info to App A
8. App A connects directly to App B's bind server

### Reference Counting

- masqued tracks how many apps reference each target
- Target app starts listening when first referenced
- Target app stops listening when reference count reaches 0
- Lazy, resource-efficient

### Teardown

1. App A disconnects from App B
2. masqued decrements reference count
3. If count reaches 0, masqued tells App B to stop listening
4. App B cleans up cross-app state

## Wire Protocol

### New Opcodes (4)

| Opcode | Name | Direction | Purpose |
|--------|------|-----------|---------|
| 80 | MSG_CROSSAPP_CONNECT | App→App | Initial connection, handshake |
| 81 | MSG_CROSSAPP_VAR_GET | App→App | Read a var from other app |
| 82 | MSG_CROSSAPP_VAR_SET | App→App | Write a var to other app |
| 83 | MSG_CROSSAPP_SIGNAL | App→App | Send signal to other app |

### Wire Format

Same 3-byte header: `[uint8 msg_type] [uint16 surface_id] [payload...]`

surface_id for cross-app messages uses a reserved value
(e.g., 0xFFFF) to distinguish from normal surface messages.

### Bind Server

App B's bind library exposes a server socket for cross-app connections.
Only listens when referenced by another app (opt-in, lazy).

## Var Declaration (Logic API)

Apps declare exposed/accepted vars programmatically:

```c
// App B declares what it exposes (read by others)
masque_bind_declare_exposed(b, "status");
masque_bind_declare_exposed(b, "version");

// App B declares what it accepts (written by others)
masque_bind_declare_accepted(b, "target");
masque_bind_declare_accepted(b, "volume");
```

### Var Caching

Cross-app var reads are cached locally. App A gets a local copy
that updates when App B pushes changes. Push-based, not pull.

## Actor Model Considerations

### What it gives

- **Isolation** — crash one app, others survive
- **Location transparency** — same protocol local and remote
- **Concurrency without locks** — sequential message processing
- **Hot code loading** — replace app code while running
- **Supervision trees** — automatic crash recovery

### What it costs

- **Message serialization overhead** — wasted work for local actors
- **No shared state** — can't do atomic cross-actor operations
- **Message ordering complexity** — cross-node delivery can be out-of-order
- **Per-actor memory overhead** — message queues, state, stack
- **Debugging difficulty** — message chains harder to trace than call stacks

### Masque-specific

The actor model doesn't change masqued's concurrency model (still
event loop + workers). It changes the **abstraction**: apps are actors,
not just processes. For masqued, minimal actor model (isolation +
message passing) is sufficient. Full Erlang-style (supervision trees,
hot code loading) is more relevant for sasquatch.

## Files to Modify

### Wire protocol
- `masque/src/com/wire.h` — add MSG_CROSSAPP_* opcodes (80-83)

### Bind library
- `masque/src/bind/bind.h` — add cross-app API
- `masque/src/bind/bind.c` — implement cross-app server and client
- `masque/src/bind/bind_crossapp.c` — new file for cross-app logic

### masqued
- `masque/src/masqued/session/session.c` — handle cross-app brokering
- `masque/src/masqued/session/crossapp.c` — new file for cross-app registry
- `masque/src/masqued/masqued.h` — add cross-app types

### Documentation
- `masque/doc/ipc_flow.md` — add cross-app section
- `masque/doc/crossapp.md` — new doc for cross-app communication

## Migration Path

1. **v1:** SubSurface with masqued relay (opaque, no cross-app comms)
2. **v2:** Cross-app comms (brokered direct, 4 opcodes)
3. **v3:** SubSurface uses cross-app comms for data flow
4. **v4:** Pub/sub topics, service mesh, advanced features

## Open Questions

1. How does masqued handle concurrent cross-app connections? Multiple
   apps connecting to the same target simultaneously.

2. What's the maximum number of cross-app connections per app? Need
   resource limits.

3. How does cross-app work over remote transports (QUIC, SSH)?
   Connection brokering needs to work across network boundaries.

4. Should cross-app signals have priority levels? Service apps might
   need higher priority than UI updates.

5. How does error propagation work? If App B crashes while App A
   is connected, how does App A find out?

6. How does sasquatch's pluggable policy engine interact with
   masqued's simple routing? Different models for different tiers.

7. What's the state model for sasquatch workers? Stateless with
   external store, or stateful with local state?

## Verification

### SubSurface

1. Create a test blueprint with SubSurface embedding a simple app
2. Verify fallback shows while embedded app loads
3. Verify signals route correctly between parent and embedded app
4. Verify dynamic app switching via Var binding
5. Verify crash recovery (embedded app dies, fallback shows)
6. Verify hot reload (embedded app blueprint changes, SubSurface updates)

### Inter-App Communication

1. Two apps establish cross-app connection via masqued brokering
2. App A reads App B's exposed vars (cached, push-based)
3. App A writes to App B's accepted vars
4. App A sends signal to App B
5. Reference counting: app stops listening when no references
6. Allowlist: masqued denies unauthorized cross-app connections
7. Dynamic: App B can add/remove exposed vars at runtime
