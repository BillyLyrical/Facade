# Hot Reload — Facade Swapping

> Status: Proposal — under discussion
> Date: 2026-07-12

## Principle

Swap facades at runtime without the app noticing. User clicks "switch to
veneer" in groucho, the app's UI seamlessly transitions from rapture to
veneer. The app's logic never stops. Its vars, signals, and poll loop
continue uninterrupted.

## Architecture

After handoff, the app talks directly to the facade via the FACE connection.
The BIND connection to masqued stays alive — used for admin commands, signals,
and vars. This BIND connection is the control channel for facade swapping.

```
Before swap:
  App ←→ BIND ←→ masqued
  App ←→ FACE ←→ rapture

After swap:
  App ←→ BIND ←→ masqued
  App ←→ FACE ←→ veneer
```

The app never reconnects to masqued. masqued tells the app's bind library
to swap its face connection.

## Flow

```
1. User clicks "switch to veneer" in groucho
2. groucho sends CMD_SWITCH_FACADE to masqued over BIND
3. masqued spawns veneer process
4. veneer sends FACE_HELLO, masqued responds with FACE_READY
5. masqued sends MSG_RECONNECT over app's BIND connection:
   payload = new facade URI
6. libmasque-bind.so receives MSG_RECONNECT in recv_one():
   - Stores new face URI
   - Disconnects old face connection
   - Connects to new facade URI
   - Sets b->face_conn
7. masqued sends NEW_SURFACE with blueprint to new facade
8. Bind lib replays cached vars to new facade
9. New facade renders the UI
10. App's masque_bind_poll loop never breaks
```

The app's signal handlers stay registered. Its var bindings stay active.
Its poll loop keeps running. There's a brief pause while the new facade
boots and gets replayed, then the UI is back.

## Var Cache

`masque_bind_send_var()` currently calls `send_to_face()` — fire and forget.
No storage. For hot reload, the bind library must cache every var it sends.

### Storage

```c
typedef struct {
    char name[128];
    uint8_t type;
    uint8_t *val;
    uint16_t val_len;
} var_cache_entry_t;
```

Added to the `masque_bind` struct:

```c
struct masque_bind {
    /* ... existing fields ... */
    var_cache_entry_t *var_cache;
    int var_cache_count;
    int var_cache_cap;
};
```

### Behaviour

| Event | Action |
|-------|--------|
| `masque_bind_send_var()` | Update cache (insert or replace by name) |
| MSG_RECONNECT received | Iterate cache, replay all entries to new facade |
| `masque_bind_disconnect()` | Free cache entries |
| Var deleted by app | Remove from cache (future: `masque_bind_del_var()`) |

### Cache rules

- Cache mirrors what the facade sees. If the app sends
  `send_var_string("count", "5")`, cache holds `{count, STRING, "5", 1}`.
- If the app sends the same var twice, cache updates (last value wins).
- On reconnect, replay in insertion order. The new facade receives the
  exact same var state as the old facade had.
- Cache is per-connection. New bind connection = empty cache.
- Cache is continuous — updated on every `send_var()`, not just on
  hot reload. This means crash recovery gets state replay for free.

### Scalars only — no blobs

The var cache holds scalar values: strings, ints, floats, bools.
Typical entries are a few bytes each. A busy app might have 20-30
vars — total cache size under 10KB. Trivial.

Large data (images, videos, audio) must NOT be sent as var values.
Instead, the app sends a **file path**:

```c
/* WRONG — blob over IPC, unbounded size */
masque_bind_send_var_string(b, "hero", raw_image_bytes);

/* RIGHT — path to file on disk */
masque_bind_send_var_string(b, "hero_image", "/path/to/hero.png");
```

The path is cached (a string). The file stays on disk. On reconnect,
the facade receives the path and re-reads the file itself. No blob
transfer, no shared memory, no disk cache in the bind library.

SHM was considered and rejected — `poll()` incompatibility makes it
unusable with the current IPC architecture. File paths are the right
abstraction: they work everywhere, cache cheaply, and keep the IPC
layer lean.

### Convention for large data

| Data type | Send as var | Cache size |
|-----------|-------------|------------|
| Counter, status, text | Scalar value directly | bytes |
| Image | File path string | ~40 bytes |
| Video | File path string | ~40 bytes |
| Audio | File path string | ~40 bytes |
| Font | File path string | ~40 bytes |
| Blueprint text | File path or inline | varies |

The facade is responsible for reading files from disk when it receives
a path. This is standard practice — facades already handle file I/O
for fonts, images, and stylesheets.

## Wire Protocol

### New opcodes

```c
#define MSG_RECONNECT          40  /* masqued → app: swap facade URI */
#define MSG_CMD_SWITCH_FACADE  61  /* app → masqued: request facade swap */
```

### MSG_RECONNECT payload

```
[uint16 uri_len] [char[] uri]
```

Masqued sends this over the app's BIND connection. The bind library
intercepts it in `recv_one()` — the app never sees it.

### MSG_CMD_SWITCH_FACADE payload

```
[uint16 facade_id_len] [char[] facade_id]
```

Sent by groucho (or any admin app) to request a facade swap for all
sessions using the current default facade. Masqued processes this and
sends MSG_RECONNECT to each affected app.

## masqued Changes

### Session tracking

masqued tracks which facade each session uses (`s->face_idx`). To swap:

1. Spawn new facade, wait for FACE_HELLO
2. For each session using the old facade:
   a. Send NEW_SURFACE to new facade with cached blueprint
   b. Send MSG_RECONNECT to app with new face URI
   c. Update `s->face_idx` to new facade
3. Decrement old facade ref count
4. If ref count = 0, kill old facade

### Blueprint cache

masqued already caches the parsed blueprint per session (`s->bp_text` or
`bp_from_db`). On swap, re-send NEW_SURFACE with the cached blueprint
to the new facade. No re-parse needed.

### i18n state

masqued sends language preference with NEW_SURFACE. The new facade
gets the same language setting. Translation is re-resolved by the new
facade from the DB — no cache transfer needed.

## Bind Library Changes

### recv_one() — MSG_RECONNECT handling

```c
case MSG_RECONNECT:
    /* 1. Parse new URI from payload */
    /* 2. Disconnect old face connection */
    /* 3. Connect to new facade URI */
    /* 4. Set b->face_conn */
    /* 5. Replay var cache to new facade */
    /* 6. Resume normal poll loop */
    break;
```

### Signal re-registration

App signal handlers (`masque_bind_on_signal()`) are stored in the bind
struct, not the face connection. They survive the swap. New facade
doesn't need to know about them — signals flow via BIND, not FACE.

Actually — signals DO flow via FACE after handoff. The app sends signals
directly to the facade. On reconnect, the bind lib updates `b->face_conn`
and subsequent `masque_bind_send_signal()` calls go to the new facade.
No re-registration needed.

### Var callback

`masque_bind_on_var()` callbacks are also in the bind struct. They fire
when the facade sends var updates. On reconnect, the new facade will
send var updates to the new face connection. The bind lib routes them
to the existing callbacks. No change needed.

## Use Cases

### User switches UI style

User prefers rapture for daily use but wants veneer for a presentation.
Clicks "switch" in groucho. UI transitions seamlessly. App keeps running.

### Debugging

Developer switches to a debug facade that logs all widget operations.
Same app, different renderer. No restart needed.

### Accessibility

User switches to a high-contrast facade. App state preserved. UI rebuilt
with different styling. No data loss.

### Facade crash recovery

If a facade crashes, masqued could auto-restart it and send MSG_RECONNECT
with the new URI. App reconnects transparently. (Requires handling
MSG_FACE_DIED → spawn new facade → MSG_RECONNECT.)

## Implementation

### Phase 1: Var cache (libmasque-bind.so)

1. Add `var_cache_entry_t` and cache fields to bind struct
2. Update `masque_bind_send_var()` to cache on send
3. Add `replay_var_cache()` helper
4. Free cache on disconnect

### Phase 2: Wire protocol

5. Add `MSG_RECONNECT = 40` to wire.h
6. Add `MSG_CMD_SWITCH_FACADE = 61` to wire.h
7. Handle MSG_RECONNECT in `recv_one()` in bind.c
8. Handle MSG_CMD_SWITCH_FACADE in masqued dispatch

### Phase 3: masqued facade swap

9. Spawn new facade, wait for FACE_HELLO
10. Send NEW_SURFACE with cached blueprint to new facade
11. Send MSG_RECONNECT to each affected app
12. Update session face_idx
13. Decrement old facade ref count, kill if zero

### Phase 4: Groucho UI

14. Add "Switch Facade" button
15. List available facades
16. Send CMD_SWITCH_FACADE on click

### Phase 5: Crash recovery

17. On MSG_FACE_DIED, auto-spawn replacement facade
18. Send MSG_RECONNECT to affected apps
19. Rebuild surface from cached blueprint
