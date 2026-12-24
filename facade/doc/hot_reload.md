# Hot Reload — Face Swapping & Blueprint Reload

> Status: Implemented (REPLACING cutover, Phase 5)


> **Surfaces are session-local** `(session, surface)`. Hot-reload
> and face swap keep the same window id; only the renderer changes.
> Never use a global surface number. See `actual_command_flow.md`.
## What It Does

Two mechanisms keep the UI alive without restarting the app:

1. **Face swap** — swap the rendering engine at runtime (flintlock → veneer)
2. **Blueprint reload** — re-parse and re-send the widget tree when the blueprint changes

Both use the **REPLACING cutover**: hide old surface → build new tree →
`OK_SURFACE(reason)` to the app → destroy old face surface if the face changed.

## Face Swap

### Flow

```
1. Admin sends CMD_SWITCH_FACE("veneer") to facaded
2. For each RUNNING surface: replace_reason=FACE_SWAP, sm_run(REPLACE)
3. FACADED → old face: CMD_HIDE_SURFACE(FACE_SWAP)
4. facaded spawns veneer (or reuses) and sends NEW_SURFACE
5. veneer sends FACE_READY
6. facaded → app: OK_SURFACE(new_uri, REASON_FACE_SWAP)
   facaded → old face: CMD_SURFACE_GONE(FACE_SWAP)  (if face changed)
7. bind lib reconnects to the new face URI and replays its var cache
8. App's facade_bind_poll loop never breaks
```

Wire: `CMD_SWITCH_FACE` (admin), `CMD_HIDE_SURFACE` (0x3B),
`CMD_OK_SURFACE` + reason, `CMD_SURFACE_GONE` (0x34) + reason.

## Blueprint Reload

```
1. Admin/app: CMD_RELOAD_BLUEPRINT
2. For each RUNNING surface: replace_reason=HOT_RELOAD, sm_run(REPLACE)
3. CMD_HIDE_SURFACE(HOT_RELOAD) → NEW_SURFACE (same face) → FACE_READY
4. OK_SURFACE(same_uri, REASON_HOT_RELOAD)
```

App helper: `facade_bind_reload(bind, bp_text)`.

## Var cache

Per-surface on the **bind** side. On `OK_SURFACE` reconnect
(first connect, swap, reload, face restart) bind replays cached vars to
the new face connection. Facaded does not own var values.

Replay only covers vars the app has already sent. After a cutover the
app must also re-publish a snapshot on `on_surface_ready` — see
`writing_apps.md` → *Re-publish on surface ready*.

## Face crash recovery

`REASON_FACE_RESTARTED` uses the same REPLACING path (respawn same face
type). `switch_face_type` is **swap-only** — crash recovery must not use it.

See `states.md`, `lifecycle/About.md`, `writing_facades.md`.
