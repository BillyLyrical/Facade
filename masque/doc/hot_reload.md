# Hot Reload — Facade Swapping

> Status: Implemented (core + groucho UI + crash recovery)
> See also: `quic.md` — QUIC transport
> See also: `proxy.md` — Remote Facades via QUIC

## What It Does

Swap facades at runtime without the app noticing. The app's logic never
stops. Its vars, signals, and poll loop continue uninterrupted.

```
Before swap:
  App ←→ BIND ←→ masqued
  App ←→ FACE ←→ rapture

After swap:
  App ←→ BIND ←→ masqued
  App ←→ FACE ←→ veneer
```

The app never reconnects to masqued. masqued tells the bind library
to swap its face connection via MSG_RECONNECT.

## Flow

```
1. Admin sends CMD_SWITCH_FACADE("veneer") to masqued
2. masqued spawns veneer process
3. veneer sends FACE_HELLO → masqued sends NEW_SURFACE (blueprint)
4. veneer sends FACE_READY
5. masqued sends MSG_RECONNECT (new face URI) to app's BIND connection
6. bind lib receives MSG_RECONNECT in recv_one():
   - disconnects old face_conn
   - connects to new facade URI
   - replays var cache to new facade
7. New facade renders the UI with current state
8. App's masque_bind_poll loop never breaks
```

## Wire Protocol

### Opcodes

```c
#define MSG_RECONNECT          40  /* masqued → app: swap facade URI */
#define MSG_CMD_SWITCH_FACADE  64  /* admin → masqued: request swap */
```

### MSG_RECONNECT payload

```
[uint16 uri_len] [char[] uri]
```

Sent by masqued over the app's BIND connection. The bind library
intercepts it in `recv_one()` — the app never sees it.

### MSG_CMD_SWITCH_FACADE payload

```
[uint16 facade_type_len] [char[] facade_type]
```

Sent by an admin app (e.g. groucho). Masqued iterates all running
sessions and swaps each one to the named facade.

## Var Cache

`masque_bind_send_var()` now caches every var it sends. On MSG_RECONNECT,
the bind lib replays the cache to the new facade.

### Storage

```c
typedef struct {
    char    name[128];
    uint8_t type;
    uint8_t *val;
    uint16_t val_len;
} var_cache_entry_t;
```

Fixed-size array in `masque_bind`: `var_cache[128]`.

### Behaviour

| Event | Action |
|-------|--------|
| `masque_bind_send_var()` | Update cache (insert or replace by name) |
| MSG_RECONNECT received | Iterate cache, replay all entries to new facade |
| `masque_bind_disconnect()` | Free cache entries |

### Rules

- Cache mirrors what the facade sees. Last value wins.
- On reconnect, replay in insertion order.
- Cache is per-connection. New bind connection = empty cache.
- Cache is continuous — updated on every `send_var()`.
  Crash recovery gets state replay for free.
- Scalars only (strings, ints, floats, bools). ~10KB max.
- Large data (images, audio) sent as file paths, not blobs.

## Files

| File | What |
|------|------|
| `masque/src/com/wire.h` | MSG_RECONNECT (40), MSG_CMD_SWITCH_FACADE (64) |
| `masque/src/bind/bind_internal.h` | var_cache_entry_t, var_cache[] in bind struct |
| `masque/src/bind/bind.c` | var_cache_update/replay/free |
| `masque/src/bind/bind_recv.c` | MSG_RECONNECT handler in recv_one() |
| `masque/src/bind/bind_admin.c` | masque_bind_cmd_switch_facade() wrapper |
| `masque/src/bind/bind.h` | masque_bind_cmd_switch_facade() declaration |
| `masque/src/masqued/session/face_swap.c` | session_switch_facade() |
| `masque/src/masqued/session/face_handlers.c` | FACE_READY sends MSG_RECONNECT, FACE_DISCONNECT → crash recovery |
| `masque/src/masqued/session/session.h` | session_switch_facade() declaration |
| `masque/src/masqued/admin/admin_cmd.c` | CMD_SWITCH_FACADE handler |
| `masque/src/masqued/masqued.h` | switch_face_type field in session struct |
| `apps/groucho/main.c` | "Switch Facade" button signal handler |
| `apps/groucho/groucho-admin-v0.1.blueprint` | Facades tab UI with Switch Facade button |

## masqued Internals

### Session struct

```c
struct masque_session {
    /* ... existing fields ... */
    char *switch_face_type;  /* non-NULL = swap in progress */
};
```

### session_switch_facade(m, new_face_type)

1. Iterates all running sessions
2. For each: sets `switch_face_type`, spawns new facade
3. New facade connects → FACE_HELLO → resolve_and_send_surface → FACE_READY
4. FACE_READY handler detects pending switch → sends MSG_RECONNECT
5. Old facade ref count decremented, killed if zero

### FACE_READY handler

```c
if (s->switch_face_type) {
    /* Send MSG_RECONNECT instead of OK_SURFACE */
    msg_buf_t msg = msg_begin(MSG_RECONNECT, 0);
    msg_append_str(&msg, f->face_uri);
    free(s->switch_face_type);
    s->switch_face_type = NULL;
    return msg_send(m->bind_srv, s->app_handle, &msg);
}
```

## What Survives the Swap

| Thing | Why |
|-------|-----|
| App logic | Never stops, never reconnects |
| Signal handlers | Stored in bind struct, not face connection |
| Var callbacks | Same — in bind struct |
| Var cache | Replayed to new facade |
| Blueprint | Re-sent via NEW_SURFACE |
| i18n state | Re-resolved by new facade from DB |

### Where the var cache lives

The var cache is in `libmasque-bind`, which is linked to the **app**,
not the facade. The cache lives in the app's process address space.

```
App process:
  libmasque-bind.so
    var_cache[128]  ← lives here

Facade process:
  libmasque-face.so
    no var cache    ← not here
```

When a facade exits (crash, restart, hot reload), the cache stays in
the app. When masqued sends MSG_RECONNECT, the bind library disconnects
the old face connection, connects to the new facade, and replays the
cache. The new facade gets the current state. The app never noticed.

If the **app** exits, the cache is lost — it's in-process memory.
But the app's state is also gone, so there's nothing to replay anyway.

The app is the constant. Facades are replaceable. That's the design.

## Crash Recovery

When a facade process crashes, masqued automatically respawns it and
reconnects the app without the app noticing.

### Flow

```
1. Facade process exits (crash, SIGKILL, etc.)
2. masqued detects disconnect → FACE_DISCONNECT handler
3. For each RUNNING session using that face:
   a. Save face type, clear old face entry
   b. Set switch_face_type (reuses swap mechanism)
   c. Spawn new face process
4. New face connects → FACE_HELLO → resolve_and_send_surface → NEW_SURFACE
5. New face sends FACE_READY → detects switch_face_type → MSG_RECONNECT
6. App bind lib reconnects, replays var cache
```

### What If Respawn Fails?

If `masque_spawn_face()` fails, the session gets `MSG_FACE_CRASHED` (the
old behavior). The app's `on_face_crashed` callback fires. No silent
failure — the app knows.

### What If the App Wasn't Running?

Sessions in state other than SESSION_RUNNING (e.g. WAITING_FACE,
WAITING_READY) can't be recovered — there's no state to replay. They
get MSG_FACE_CRASHED and die.

## What Doesn't Change

- Widget tree format
- Wire protocol
- App API (`libmasque-bind`)
- Facade API (`libmasque-face`)

## Use Cases

| Case | What happens |
|------|-------------|
| UI style switch | rapture → veneer, same app state |
| Debug mode | Switch to facade that logs widget ops |
| Accessibility | Switch to high-contrast facade |
| Crash recovery | Auto-restart facade, MSG_RECONNECT |
| Device migration | QUIC + MSG_RECONNECT = follow the user |

