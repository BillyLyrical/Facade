# State/Variable System Serendipities

Vars are typed values with string names, pushed from app to facade.
Signals are events with string names, pushed from facade to app.
Two directions, two concerns, one protocol.

```
App → facade:  MSG_FACE_VAR(name, type, value)     state push
Facade → app:  MSG_FACE_SIGNAL(name, type, value)  event push
```

No request/response. No polling. No shared state. The app pushes
vars when they change. The facade pushes signals when the user acts.
Both are independent. Both are small (~50 bytes). Both are immediate.

## Vars are declarative

The app says what value a var has. It doesn't say how to update the
widget, which property to set, or what animation to play. It just
sends `var("count", 42)`.

The facade knows the widget tree. It knows which widgets bind to
"count". It updates them. The app doesn't know about widgets. The
facade doesn't know about app logic. The var name connects them.

```
App:        var("count", 42)           — "count is 42"
Blueprint:  Var[ bind("count") ]       — "this widget shows count"
Facade:     label_set_text(label, "42") — "update the label"
```

Three layers. Three concerns. No coupling.

## Vars are typed

Four types: string, int, float, bool. That's it.

| Tag | Type | Size |
|-----|------|------|
| 1 | string | length-prefixed UTF-8 |
| 2 | int | 8 bytes (i64 LE) |
| 3 | float | 8 bytes (f64 LE) |
| 4 | bool | 1 byte |

No arrays. No objects. No nested structures. Scalars only.

This constraint is a feature:
- **Wire format is compact** — no JSON overhead, no schema negotiation
- **Cache is simple** — fixed-size entries, no deep copying
- **Replay is trivial** — iterate cache, send each entry
- **Validation is trivial** — check type tag, read fixed-size value
- **Every language can handle scalars** — no marshalling complexity

Large data (images, audio, documents) is sent as file paths, not
blobs. The var points to the data. The data lives on disk.

## The var cache

Every `masque_bind_send_var()` caches the value. The cache is in the
bind library, per-connection.

```c
typedef struct {
    char    name[128];
    uint8_t type;
    uint8_t *val;
    uint16_t val_len;
} var_cache_entry_t;
```

The cache gives us things for free:

| Event | What happens | Why it works |
|-------|-------------|-------------|
| Hot reload | MSG_RECONNECT → replay cache | New facade gets current state |
| Crash recovery | Face dies → respawn → replay cache | New face gets current state |
| Device migration | MSG_RECONNECT with QUIC URI → replay cache | New device gets current state |
| Offline reconnect | Reconnect → replay cache | User sees last-known state |

The cache is continuous — updated on every send. It's always current.
It's always ready. No explicit snapshot, no checkpoint, no "save
state" operation.

## Vars are stateless messages

Each var update is independent. `var("count", 42)` doesn't depend on
the previous value. It doesn't need context. It's a complete
statement: "count is 42."

This means:
- **No connection state needed** — interpret any message in isolation
- **No ordering dependency** — messages can be reordered (within reason)
- **No acknowledgment needed** — fire and forget, last value wins
- **No session state in the protocol** — state is in the app and the cache

## Last value wins

If the app sends `var("count", 1)` then `var("count", 2)`, the facade
sees 2. The intermediate value is lost. This is correct — the facade
only cares about the current state, not the history.

This means:
- **No sequence numbers** — no ordering guarantees needed
- **No deduplication** — duplicate messages are idempotent
- **No buffering** — the facade applies immediately
- **No replay protection** — replaying the same value is a no-op

## Vars drive widgets, not the other way

The app pushes vars. The facade updates widgets. Widgets don't pull
vars. There's no "get" operation. The app is the source of truth.

```
App: var("temp", 22.5)  →  facade: thermometer widget shows 22.5
App: var("temp", 23.0)  →  facade: thermometer widget shows 23.0
```

The facade doesn't ask "what is temp?" The app tells it. Push, not
pull. This simplifies the protocol — no query messages, no responses,
no caching on the facade side.

## One var, many widgets

A var can drive multiple widgets. `bind("count")` on a Label and a
ProgressBar — both update when count changes.

```
Label[ text("0") Var[ bind("count") ] ]
ProgressBar[ value(0) Var[ bind("count") ] ]
```

The app sends one var update. The facade updates all bound widgets.
No fan-out logic in the app. The facade handles it.

## Signals are the reverse direction

Signals are events from facade to app. `onclick("increment")` sends
the string "increment" to the app. The app decides what to do.

```
User clicks Button[ onclick("increment") ]
  → facade sends signal("increment")
  → app receives signal
  → app increments count
  → app sends var("count", 43)
  → facade updates Label[ bind("count") ]
```

The signal is a name. The var is a value. The app connects them.
The blueprint declares the connections. The facade delivers the
messages.

## Signals and vars are independent

Signals don't trigger vars directly. The app decides what vars to
update in response to signals. The facade doesn't know the
relationship.

This means:
- **The app is testable** — send signal, check vars, no UI needed
- **The facade is replaceable** — any facade delivers the same signals
- **The blueprint is safe** — signals are strings, not code
- **The protocol is simple** — just two message types in each direction

## The var cache enables device migration

When a user switches devices (phone → laptop), the new facade needs
the current state. The var cache provides it.

```
1. User disconnects from phone
2. User connects from laptop
3. MSG_RECONNECT sent to app's bind library
4. Bind lib disconnects old face, connects to new face
5. Bind lib replays var cache to new face
6. New facade renders with current state
```

The app never stops. The vars are cached. The replay is automatic.
The user picks up where they left off.

## The var cache enables crash recovery

When a facade crashes, masqued spawns a new one and sends
MSG_RECONNECT. The bind lib replays the cache. The new facade
gets the current state.

```
1. Facade crashes
2. Masqued detects disconnect
3. Masqued spawns new facade
4. MSG_RECONNECT sent to app
5. Bind lib replays var cache
6. New facade renders with current state
```

The app never knows the facade crashed. The vars are cached. The
replay is automatic. The user sees a brief flicker at most.

## Vars are the minimal state representation

A var is a name, a type, and a value. That's the minimal
representation of application state. No schema, no structure, no
relationships.

This constraint means:
- **Cache is small** — 128 entries × ~130 bytes = ~16KB per connection
- **Replay is fast** — 128 sends, each ~50 bytes = ~6KB on the wire
- **Serialization is trivial** — name + type + value, no nesting
- **Every language handles it** — no complex data structures needed

For most apps, 128 vars is plenty. A counter app uses 1-2 vars.
A dashboard uses 10-20. A complex editor might use 50-100.

## Vars enable optimistic updates

The facade can update a widget immediately when the user interacts,
before the app confirms.

```
User clicks "+1"
  → facade: label shows "6" immediately (optimistic)
  → signal("increment") sent to app
  → app: count = 6
  → app: var("count", 6) sent to facade
  → facade: label already shows 6, no change
```

If the app rejects the action:
```
  → app: var("count", 5) sent to facade
  → facade: label shows 5 (rolls back optimistic update)
```

The facade doesn't know if the app accepted or rejected. It just
applies vars as they arrive. Optimistic updates are a facade-side
pattern, not a protocol feature.

## Vars enable offline mode

Cached tree + cached vars = the facade can render the last-known
state without a connection.

```
User opens app offline:
  → facade loads cached tree
  → facade loads cached var values
  → UI renders (read-only, last known state)

Connection resumes:
  → var cache replays
  → facade shows current state
```

The tree is already cached (blueprint cache). The vars are already
cached (var cache). Offline is a natural consequence of caching.

## Vars are the contract between app and facade

The app sends vars. The facade receives them. The blueprint declares
the bindings. That's the entire contract.

If a var is declared in the blueprint (`Var[ bind("count") ]`), the
app should send it. If the app sends a var not in the blueprint, the
facade ignores it. If the blueprint declares a var the app doesn't
send, the default value applies.

The var name is the contract. The type is the contract. The value
is the data. Everything else is implementation.
