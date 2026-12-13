# visage

Facaded Face explorer: set the face for an app (or all apps) on the fly.

## What it does

Sends `CMD_SWITCH_FACE` to facaded so a live session can change renderer
(veneer / rapture / dandy / cockpit) without restarting the app. facaded
runs the REPLACE path (`switch_face_type` → spawn target face → hide old →
send tree → OK_SURFACE with `REASON_FACE_SWAP`).

Also queries `CMD_STATE_SESSIONS` (admin) and shows live running apps as
`name[identity] ×n` (`*` = admin) in the `sessions` var — on surface
ready, Refresh click, and every ~2s while the poll loop runs.

### Future

- Target any selected session (or empty filter = all apps), not just demo
  target `countdown`
- Write face prefs to the user DB

## Why admin

`CMD_SWITCH_FACE` and `CMD_STATE_SESSIONS` are admin-only in `admin_cmd.c`.
The app HELLOs as `visage` with `is_admin=1` and must be listed in
`~/.facade/config` → `[prefs] admin = …`.

## Files

- `main.c` — connect, admin HELLO, register, face signals, session list
- `visage.face` — 4 face buttons + sessions list + status
- `Makefile` — `make install` → `~/bin/` + `~/.facade/apps/{identity}/`

## Signals

| Signal | Action |
|--------|--------|
| `face_veneer` | switch face → veneer |
| `face_rapture` | switch face → rapture |
| `face_dandy` | switch face → dandy |
| `face_cockpit` | switch face → cockpit |
| `refresh_sessions` | re-query STATE_SESSIONS |

## Build / install

```bash
make -C apps/visage install
# add to ~/.facade/config: admin = groucho, fonzie, visage
```

## Demo

1. Start countdown (any face)
2. Start visage
3. Click Rapture / Cockpit / … — countdown’s window swaps renderer live
4. Session list shows running apps (auto-refresh + Refresh button)
