# visage

Facaded Face explorer: try faces on a live app, then commit the choice
to the registry.

## What it does

Two separate moves:

| Action | Wire | Effect |
|--------|------|--------|
| **Try (hot-swap)** | `CMD_SWITCH_FACE(face, app_filter)` | Live renderer swap for that app only; no DB write |
| **Commit to registry** | `CMD_REGISTER_LOGIC(logic, bp, face, …)` | Writes `logic_registrations.face_id` — used on next REGISTER |

Lists:

- **Running apps** — `CMD_STATE_SESSIONS` (deduped HELLO names)
- **Registered faces** — `CMD_STATE_FACES` (ids from the `faces` table)
- **Registry label** — `CMD_STATE_LOGICS` + `CMD_STATE_BLUEPRINTS` for bp lookup

ComboBox `onchange` sends an index on veneer; visage resolves it against
the parallel arrays (bare names also accepted).

`face_options` / `app_options` are change-gated in the STATE_* handlers
(veneer rebuilds the combo on every push; the poll is 2.5s). A reattached
face never resees them that way — `on_surface_ready` re-pushes both lists
unconditionally (cache may be empty, list unchanged).

## Flow

1. Start target app (e.g. countdown) + visage  
2. Pick **app** + **face** → **Try** — window swaps, app keeps running  
3. Try others until happy  
4. **Commit to registry** — next launch uses that face via `resolve_app_face`  
5. Refresh keeps lists live (~2.5s for sessions/faces)

## Why admin

`CMD_SWITCH_FACE`, `CMD_STATE_*`, `CMD_REGISTER_LOGIC` are admin-only.
HELLO as `visage` with `is_admin=1`; list in `~/.facade/config`
`[prefs] admin = …`.

## Files

- `main.c` — lists, try/commit, STATE parsers  
- `visage.face` — two combos + Try/Commit/Refresh  
- `README.md` — human build/run  
- `Makefile` — `make install` → `~/bin/` + `~/.facade/apps/{identity}/`

## Signals

| Signal | Action |
|--------|--------|
| `app_pick` | select app (index or name) |
| `face_pick` | select face (index or name) |
| `try_face` | targeted hot-swap |
| `commit_face` | write face to `logic_registrations` |
| `refresh` | re-query sessions/faces/logics/blueprints |

## Build / install

```bash
make -C apps/visage install
# config: admin = groucho, fonzie, visage
```

## Demo

1. `countdown` + `visage`
2. App=countdown, Face=flintlock → Try — countdown window becomes flintlock
3. Face=dandy → Try — swaps again
4. Commit — status `saved: countdown → dandy`
5. Restart countdown — opens on dandy (registry), not the old default
