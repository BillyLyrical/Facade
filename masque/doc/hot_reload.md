# Hot Reload — Facade Swapping & Blueprint Reload

> Status: Implemented (facade swap + blueprint reload + crash recovery)

## What It Does

Two mechanisms keep the UI alive without restarting the app:

1. **Facade swap** — swap the rendering engine at runtime (rapture → veneer)
2. **Blueprint reload** — re-parse and re-send the widget tree when the blueprint changes

Both use the same pattern: close old surface → send new surface → facade rebuilds.

## Facade Swap

### Flow

```
1. Admin sends CMD_SWITCH_FACADE("veneer") to masqued
2. masqued spawns veneer process
3. veneer sends FACE_HELLO → masqued sends NEW_SURFACE (blueprint)
4. veneer sends FACE_READY
5. masqued sends MSG_RECONNECT (new face URI) to app's BIND connection
6. bind lib receives MSG_RECONNECT:
   - disconnects old face_conn
   - connects to new facade URI
   - replays var cache to new facade
7. New facade renders the UI with current state
8. App's masque_bind_poll loop never breaks
```

### Wire Protocol

```
MSG_RECONNECT (40)         — broker → app: swap facade URI
MSG_CMD_SWITCH_FACADE (64) — admin → broker: request swap
```

`MSG_RECONNECT` payload: `[uint16 uri_len] [char[] uri]`

## Blueprint Reload

### Flow

```
1. Groucho sends CMD_RELOAD_BLUEPRINT to masqued
2. masqued iterates all sessions/surfaces
3. For each running surface:
   a. Send MSG_CLOSE_SURFACE to face (destroy old widgets)
   b. Re-parse blueprint from filesystem/DB
   c. Send MSG_NEW_SURFACE with new tree
4. Facade receives close → rebuilds on new surface
```

### Wire Protocol

```
MSG_CMD_RELOAD_BLUEPRINT (65) — admin → broker: re-send tree
MSG_CLOSE_SURFACE (32)        — broker → face: destroy widgets
MSG_NEW_SURFACE (31)          — broker → face: new tree to render
```

## Crash Recovery

When a facade process crashes, masqued automatically respawns it.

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

If respawn fails, the session gets `MSG_FACE_CRASHED`. The app's
`on_face_crashed` callback fires.

## Var Cache

`masque_bind_send_var()` caches every var on send. On MSG_RECONNECT,
the bind lib replays the cache to the new facade. Per-surface — each
surface has its own cache.

```c
typedef struct {
    uint16_t surface_id;
    ipc_client_t *face_conn;
    var_cache_entry_t var_cache[128];
    int var_cache_count;
} bind_surface_t;
```

| Event | Action |
|-------|--------|
| `masque_bind_send_var()` | Update cache (insert or replace by name) |
| MSG_RECONNECT received | Replay only that surface's cache to new facade |
| `masque_bind_disconnect()` | Free all surface caches |

## What Survives

| Thing | Why |
|-------|-----|
| App logic | Never stops, never reconnects |
| Signal handlers | In bind struct, not face connection |
| Var callbacks | Same — in bind struct |
| Var cache | Per-surface, replayed to new facade |
| Blueprint | Re-resolved from filesystem/DB |
| i18n state | Re-resolved by new facade |

## Shutdown Cleanup

`masqued_free()` sends SIGTERM to all face processes before cleanup.
Previously faces were orphaned — now they're killed cleanly.

## Files

| File | Role |
|------|------|
| `masque/src/com/wire.h` | MSG_RECONNECT (40), CMD_SWITCH_FACADE (64), CMD_RELOAD_BLUEPRINT (65) |
| `masque/src/bind/bind_recv.c` | MSG_RECONNECT handler, per-surface var cache replay |
| `masque/src/bind/bind_admin.c` | `masque_bind_cmd_switch_facade()`, `masque_bind_cmd_reload_blueprint()` |
| `masque/src/masqued/session/face_swap.c` | `session_switch_facade()` — iterates sessions, spawns new face |
| `masque/src/masqued/session/face_handlers.c` | FACE_READY sends MSG_RECONNECT, FACE_DISCONNECT → crash recovery |
| `masque/src/masqued/admin/admin_cmd.c` | CMD_SWITCH_FACADE, CMD_RELOAD_BLUEPRINT handlers |
| `masque/src/masqued/masqued.c` | `masqued_free()` kills face processes on shutdown |
| `facades/veneer/main.c` | `on_close` callback, `rebuild_tree` idle handler |
