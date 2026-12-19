# Inter-App Communication

> Status: HYPOTHETICAL — parked, do not implement from this doc as-is.
> This is a proposal for the committee to discuss, not a work plan.
> A first implementation existed (broker relay + bind API) and was excised
> 2026-12-19 (commit 9ab1d48): zero consumers, allowlist was a no-op stub
> (any app could read/write any other app's vars), and the doc's wire sketch
> is stale — CMD_CROSSAPP@0x40 collides with VAR_SET; cross-app had shipped
> as flat opcodes 0x03–0x06, now also removed. Signed ids + 16-byte header
> contradict Topology A. `new_wire_COMMANDS.md` never existed.
> Preconditions to revisit: a concrete app pair that needs it (from demo
> canvassing), and the wire rethink settling addressing first.
> Open decision inherited by subsurface.md: relay via facaded vs direct
> app-to-app after handshake. Current lean: relay stays (simpler, keeps
> auth in one place).

## What it is

Apps talk to each other through facaded-brokered connections.
Enables: SubSurface embedding, service apps (file picker, clipboard),
admin monitoring, app collaboration.

## Architecture

Brokered direct (same pattern as app↔face):

```
App A → facaded: "I want to talk to App B"
    → facaded checks allowlist
    → facaded brokers connection info
    → App A connects directly to App B
    → They exchange CMD_CROSSAPP messages
```

facaded brokers the initial connection, then apps talk directly.

## Wire protocol

CMD_CROSSAPP (0x40) with sub-commands:

| SUB | Name | Dir | Ack | Purpose |
|-----|------|-----|-----|---------|
| 0 | CROSSAPP_CONNECT | App→App | OK(sub=CROSSAPP) | Initial handshake |
| 1 | CROSSAPP_VAR_GET | App→App | VAR_SET (with value) | Read var from other app |
| 2 | CROSSAPP_VAR_SET | App→App | OK(sub=CROSSAPP) | Write var to other app |
| 3 | CROSSAPP_SIGNAL | App→App | — | Send signal to other app |

See `new_wire_COMMANDS.md` for full command tree.

## Addressing

Cross-app messages use the standard 16-byte header:

- **session_id** (signed): positive = routable session, negative = local-only
- **surface_id** (signed): positive = window (forward), negative = context (backward)

App A addresses App B by:
- **Name** → facaded resolves to session_id (human-readable)
- **Session ID** → direct routing (runtime precision)

Negative surface IDs in cross-app context: App B can have multiple
concurrent contexts (workers, threads). Negative surface = specific
context to address. App-defined semantics (see `new_wire_plan.md`).

## Lifecycle

### Connection setup
1. App A queries facaded: "who can I talk to?"
2. App A requests connection to App B
3. Facaded checks allowlist
4. Facaded notifies App B: "App A wants to talk"
5. App B declares exposed/accepted vars via logic API
6. Facaded sends App B's connection info to App A
7. App A sends CROSSAPP_CONNECT to App B
8. App B sends OK(sub=CROSSAPP) back

### Reference counting
- Facaded tracks how many apps reference each target
- Target starts listening when first referenced
- Target stops listening when reference count reaches 0

### Teardown (three-body protocol)
1. App A disconnects from App B
2. Facaded decrements reference count
3. If count reaches 0, facaded tells App B to stop listening
4. If App B crashes while App A is connected:
   - Facaded detects crash (waitpid)
   - Facaded notifies App A: WORKER_DIED or CLOSE(sub=LAST)
   - App A decides: reconnect or quit

## Var declaration (Logic API)

```c
// App B declares what it exposes (read by others)
facade_bind_declare_exposed(b, "status");
facade_bind_declare_exposed(b, "version");

// App B declares what it accepts (written by others)
facade_bind_declare_accepted(b, "target");
facade_bind_declare_accepted(b, "volume");
```

Cross-app var reads are cached locally. Push-based, not pull.

## Security

- Facaded enforces per-app allowlist (configurable via groucho)
- Each app declares exposed/accepted vars (opt-in)
- Cross-app messages go through facaded for auth, then direct for data

## Files to modify

| File | Change |
|------|--------|
| `facade/src/com/wire.h` | CMD_CROSSAPP (0x40) already in new wire spec |
| `facade/src/bind/bind.h` | Add cross-app API |
| `facade/src/bind/bind_crossapp.c` | New file: cross-app logic |
| `facade/src/facaded/session/crossapp.c` | New file: cross-app registry |
| `facade/src/facaded/facaded.h` | Add cross-app types |

## Verification

1. Two apps establish cross-app connection via facaded brokering
2. App A reads App B's exposed vars (cached, push-based)
3. App A writes to App B's accepted vars
4. App A sends signal to App B
5. Reference counting: app stops listening when no references
6. Allowlist: facaded denies unauthorized cross-app connections
7. Crash recovery: App B crashes → App A gets CLOSE notification
