# Hot Reload — Face Swapping & Blueprint Reload

> Status: Implemented (face swap + blueprint reload + crash recovery)

## What It Does

Two mechanisms keep the UI alive without restarting the app:

1. **Face swap** — swap the rendering engine at runtime (rapture → veneer)
2. **Blueprint reload** — re-parse and re-send the widget tree when the blueprint changes

Both use the same pattern: close old surface → send new surface → face rebuilds.

## Face Swap

### Flow

```
1. Admin sends CMD_SWITCH_FACE("veneer") to facaded
2. facaded spawns veneer process
3. veneer sends FACE_HELLO → facaded sends NEW_SURFACE (blueprint)
4. veneer sends FACE_READY
5. facaded sends MSG_RECONNECT (new face URI) to app's BIND connection
6. bind lib receives MSG_RECONNECT:
   - disconnects old face_conn
   - connects to new face URI
   - replays var cache to new face
7. New face renders the UI with current state
8. App's facade_bind_poll loop never breaks
```

### Wire Protocol

```
MSG_RECONNECT (40)         — broker → app: swap face URI
MSG_CMD_SWITCH_FACE (64) — admin → broker: request swap
```

`MSG_RECONNECT` payload: `[uint16 uri_len] [char[] uri]`

## Blueprint Reload

### Flow

```
1. Groucho sends CMD_RELOAD_BLUEPRINT to facaded
2. facaded iterates all sessions/surfaces
3. For each running surface:
   a. Send MSG_CLOSE_SURFACE to face (destroy old widgets)
   b. Re-parse blueprint from filesystem/DB
   c. Send MSG_NEW_SURFACE with new tree
4. Face receives close → rebuilds on new surface
```

### Wire Protocol

```
MSG_CMD_RELOAD_BLUEPRINT (65) — admin → broker: re-send tree
MSG_CLOSE_SURFACE (32)        — broker → face: destroy widgets
MSG_NEW_SURFACE (31)          — broker → face: new tree to render
```

## Crash Recovery

When a face process crashes, facaded automatically respawns it.

### Flow

```
1. Face process exits (crash, SIGKILL, etc.)
2. facaded detects disconnect → FACE_DISCONNECT handler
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

`facade_bind_send_var()` caches every var on send. On MSG_RECONNECT,
the bind lib replays the cache to the new face. Per-surface — each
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
| `facade_bind_send_var()` | Update cache (insert or replace by name) |
| MSG_RECONNECT received | Replay only that surface's cache to new face |
| `facade_bind_disconnect()` | Free all surface caches |

## What Survives

| Thing | Why |
|-------|-----|
| App logic | Never stops, never reconnects |
| Signal handlers | In bind struct, not face connection |
| Var callbacks | Same — in bind struct |
| Var cache | Per-surface, replayed to new face |
| Blueprint | Re-resolved from filesystem/DB |
| i18n state | Re-resolved by new face |

## Shutdown Cleanup

`facaded_free()` sends SIGTERM to all face processes before cleanup.
Previously faces were orphaned — now they're killed cleanly.

## Files

| File | Role |
|------|------|
| `facade/src/com/wire.h` | MSG_RECONNECT (40), CMD_SWITCH_FACE (64), CMD_RELOAD_BLUEPRINT (65) |
| `facade/src/bind/bind_recv.c` | MSG_RECONNECT handler, per-surface var cache replay |
| `facade/src/bind/bind_admin.c` | `facade_bind_cmd_switch_face()`, `facade_bind_cmd_reload_blueprint()` |
| `facade/src/facaded/session/face_swap.c` | `session_switch_face()` — iterates sessions, spawns new face |
| `facade/src/facaded/session/face_handlers.c` | FACE_READY sends MSG_RECONNECT, FACE_DISCONNECT → crash recovery |
| `facade/src/facaded/admin/admin_cmd.c` | CMD_SWITCH_FACE, CMD_RELOAD_BLUEPRINT handlers |
| `facade/src/facaded/facaded.c` | `facaded_free()` kills face processes on shutdown |
| `faces/veneer/main.c` | `on_close` callback, `rebuild_tree` idle handler |
