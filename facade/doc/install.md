# Facade Installation & Configuration

## Prerequisites (Debian/Ubuntu)

```bash
sudo apt install \
  build-essential pkg-config \
  libsqlite3-dev libssl-dev \
  libgtk-3-dev libcmark-dev
```

| Package | Required by | Why |
|---------|-------------|-----|
| `build-essential` | all | gcc, make |
| `pkg-config` | veneer, fonzie | library detection |
| `libsqlite3-dev` | facaded | database (`sqlite3.h`) |
| `libssl-dev` | facaded | TLS/QUIC (`libssl`, `libcrypto`) |
| `libgtk-3-dev` | veneer | GTK3 face |
| `libcmark-dev` | veneer | CommonMark/Markdown widget |

**Vendored (no system install needed):**
- NNG (IPC transport) — `nng/`
- picoquic (QUIC transport) — `picoquic/`
- Clay + raylib (rapture face) — `faces/rapture/`

**Optional:**
- `libmagickwand-dev` — fonzie app (image processing)
- `libjansson-dev` — `apps/facade-acme` only (JSON-lines control CLI); not required for bind/face/facaded

## Quick Setup

```bash
tools/setup.sh         # first-time: create dirs, config, DB, systemd service
tools/update.sh        # build + install everything + restart
```

That's it. `update.sh` handles the full cycle: stop running processes, rebuild
all binaries, install libs to `~/.facade/lib/`, install binaries to `~/bin/`,
clean stale logs, and restart facaded.

`setup.sh` also bootstraps the groucho admin app:
- Seeds face binaries found in `~/bin` into the DB **face registry** (see below)
- Registers groucho blueprint with veneer as default face
- Creates `~/.facade/apps/groucho` symlink to the identity directory

See `tools/about.md` for all available scripts.

### First-run split: setup.sh · facade-wiz · groucho

New users do **not** need the wizard to get a working home — `setup.sh` is
enough (batch, no display). The wizard is an **optional** interactive pass for
picking defaults before facaded is enabled.

| Layer | When | What |
|-------|------|------|
| **`tools/setup.sh`** | Always (batch truth) | Dirs, create-if-missing config, empty DB schema, seed `font_types` + faces from `~/bin`, libs, systemd unit. Idempotent. |
| **`apps/facade-wiz/`** (under **squiz**) | Optional, new users | Walks default face, font size, optional style file, optional i18n import. **No facaded, no systemd, no `[prefs] admin`.** Ensures setup ran, writes the same config/DB, exits. |
| **groucho** / **fonzie** | After facaded is up | Ongoing admin (faces, prefs, `CMD_SET_STYLE`, font types). Never first-boot-only. |

```bash
tools/setup.sh    # or skip if facade-wiz will run it for you
tools/update.sh   # builds facade-wiz + faces into ~/bin

# optional GUI first-run (needs an installed face, e.g. veneer):
squiz -f "$HOME/bin/veneer" \
      -b "$HOME/.facade/apps/facade-wiz/facade-wiz.face" \
      -l "$HOME/bin/facade-wiz"

systemctl --user enable --now facaded
```

**CSS / styles live under** `$FACADE_HOME/styles/{facade-kv,gtk3}/`. The wizard
only *picks* an existing file name; binding path → (face, app) is `style_prefs`
via groucho `CMD_SET_STYLE` once facaded runs. Global colors stay in config
`[face]` (bundled as facade-kv on NEW_SURFACE).

**Fonts:** setup seeds nine `font_types` via fontconfig. Wizard may set
`font_size` only — full type assignment is fonzie/groucho (`todo/font_type.md`).

**Apps ship `.face` + `.i18n`:** blueprint import layout is
`facade/todo/blueprint_install.md` (`apps/{identity}/blueprints/` +
`i18n/`). Wizard does not replace that install path.

## Directory Layout

```
~/.facade/                 # FACADE_HOME — all runtime state
  config                  # INI config (preserved across updates)
  db/facade.db            # SQLite database (preserved)
  lib/                    # shared libs — refreshed by update.sh
  log/                    # log files — cleaned by update.sh
  sock/                   # IPC sockets (created at runtime)
  styles/                 # GTK3/CSS stylesheets for faces
    facade-kv/            # generic key=value stylesheets
    gtk3/                 # GTK CSS stylesheets
  apps/                   # per-app directories
    groucho/              # admin app (ongoing setup after facaded)
      admin-v0.1.face   # blueprint files (by extension)
    facade-wiz/           # optional first-run wizard (squiz; see split above)
      facade-wiz.face
    fonzie/               # font selector app
      fonzie.face
    countdown/            # timer app
      countdown.face
  i18n/                   # personal translation overrides (preserved)
```

**What update.sh refreshes:** `~/bin/*`, `~/.facade/lib/*`
**What update.sh preserves:** config, DB, blueprints, i18n

## Scripts

| Script | Purpose |
|--------|---------|
| `tools/setup.sh` | First-time **batch** environment: dirs, config, DB schema, seeds, systemd |
| `tools/update.sh` | Stop, rebuild, install, restart |
| `tools/clean.sh` | Remove build artifacts and stale logs |
| `tools/logs.sh` | View or clear log files |
| `tools/i18n.sh` | Polyglot wrapper: index, list, import, zip |
| `tools/test.sh` | Run test suites |
| `tools/deploy.sh` | Deploy to remote machine via rsync/ssh |
| `apps/facade-wiz` | Optional interactive first-run under squiz (not a `tools/` script) |

Full docs: `tools/about.md`

## FACADE_HOME

All paths derive from `$FACADE_HOME`. Defaults to `~/.facade`.

```bash
# Dev mode
export FACADE_HOME=/home/clam/dev/Facade/tests/tmp/.face

# Production (default)
unset FACADE_HOME
```

## Configuration

`$FACADE_HOME/config` — INI format. Created by `setup.sh` if missing.

```ini
[broker]
listen = unix:///home/user/.facade/sock/facaded.sock
face_listen = unix:///home/user/.facade/sock/face.sock
db_path = /home/user/.facade/db/facade.db
blueprint_dir = /home/user/.facade/apps

[prefs]
admin = groucho

[face]
default = /home/user/bin/veneer
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

Full reference: `facade/doc/config.md`

## Peer / QUIC (multi-host, optional)

Local UDS is the default. To accept or dial **broker↔broker** QUIC peers:

1. **Certs (demo self-signed only):**
   ```bash
   FACADE_HOME=~/.facade tools/quic_certs.sh
   # → ~/.facade/certs/{cert,key}.pem
   ```
2. **Config** — add `[transport]` + `[peers]` (see [`config.md`](config.md) and the one-pager [`demo_peer.md`](demo_peer.md)).
   - Non-loopback `quic_listen` **requires** `quic_psk` (facaded refuses to start otherwise).
   - `share` empty = nothing crosses (deny-by-default).
3. **Logs** — peer HELLO / share lines live in `~/.facade/log/facaded.log`; how to read them: [`debug_logs.md`](debug_logs.md).

Scripted check on one machine: `./test/quic/test_net.sh` (LAN IP) or `./test/quic/test_peer.sh` (loopback).  
Remote deploy: `tools/deploy.sh user@host` then apply peer config on **both** hosts (see deploy.sh header + `demo_peer.md`).

## Face registry

Installed **renderers** (faces) live in the SQLite `faces` table — not on a
filesystem scan. Admin tools and facaded spawn paths read this registry.

| Column | Meaning |
|--------|---------|
| `id` | Short name used on the wire (`veneer`, `rapture`, …) |
| `path` | Absolute path to the face binary |
| `name` | Display name (often same as `id`) |
| `is_default` | 0/1 — one default row for “default face” in the store |

```bash
sqlite3 ~/.facade/db/facade.db 'SELECT id, path, is_default FROM faces;'
```

### Add a face

Ways a face **enters** the registry:

1. **`tools/setup.sh`** — seeds `~/bin/{veneer,rapture,cockpit,dandy}` with
   `INSERT OR IGNORE` when the binary exists. Default is set only on the
   first seed (later runs keep the user’s choice).
2. **Admin wire API** — `CMD_ADD_FACE` / `facade_bind_cmd_add_face(b, id, path, name)`
   (admin session only).
3. **Groucho → Faces → Scan** — probes a fixed list under `~/bin` and
   registers each executable it finds, then refreshes the list.
4. **Direct SQL** — not recommended; prefer the admin API so facaded and
   tools stay consistent.

After adding a **new** face binary via `tools/update.sh` (copy into
`~/bin`), run setup again, Scan in groucho, or send `CMD_ADD_FACE` —
`update.sh` alone does not insert registry rows.

### Remove a face

- **Admin wire API** — `CMD_REMOVE_FACE` / `facade_bind_cmd_remove_face(b, id)`
- **Groucho → Faces → Remove** (select id first)

Removing a row does **not** delete the binary under `~/bin`. Surfaces still
using that face type will fail on next spawn/swap until another face is
registered or a path is supplied.

### List faces (admin tools)

```c
facade_bind_cmd_query_faces(b);   /* CMD_STATE_FACES */
/* reply: u16 count; per row: str id, str path, str name, u8 is_default */
```

Parse in `on_state` when `cmd == CMD_STATE_FACES` (same pattern as
`CMD_STATE_SESSIONS`). This is **registered** faces, not “currently
running” renderer processes.

### How spawn resolves a name

`facaded` → `spawn.c` `resolve_face_path()`:

1. If `face_type` looks like a path (`/…`, `./…`, `../…`) and is executable,
   use it directly.
2. Else look up `id` in the `faces` table (`store_face_get`).
3. Else log `SPAWN: face '…' not found` and fail the surface.

So the registry is the **name → binary** map facaded actually spawns.
Config `[face] default` is only the **startup** default path/name — it is
not a substitute for registering alternate faces.

### Registry vs config vs running

| Source | Answers | Not |
|--------|---------|-----|
| `faces` table / `CMD_STATE_FACES` | What is **installed** (id → path) | What is running now |
| Config `[face] default` / `--face` | Which face facaded uses when no other choice | Full list of faces |
| Live `m->faces[]` / session surfaces | Which face processes are **up** for sessions | Everything on disk |

Blueprints (`.face` UI files) are a separate install path — see
[`facade/todo/blueprint_install.md`](../todo/blueprint_install.md) and
`LETS_GET_STARTED.md` §2b. Do not store renderer binaries in the
blueprint dirs.

## Production Setup (Remote Machine)

```bash
# From dev machine
tools/update.sh                     # build locally first
tools/deploy.sh user@remote-host    # ship binaries + libs

# Or manual
scp ~/bin/* user@remote:~/bin/
scp ~/.facade/lib/libfacade-*.so user@remote:~/.facade/lib/
ssh user@remote tools/setup.sh
ssh user@remote tools/update.sh
```

**After deploy (peer demo):** configure `[transport]` + `[peers]` on each host (different IPs, shared `quic_psk`). One-pager: [`demo_peer.md`](demo_peer.md). A future `tools/demo_remote.sh` may wrap `test/quic/test_net.sh` against a `PEER=` target — not implemented yet; see header of `tools/deploy.sh`.

## Systemd

`setup.sh` installs a user service:

```bash
systemctl --user enable --now facaded   # start + boot
systemctl --user status facaded         # check
systemctl --user restart facaded        # restart
tools/logs.sh facaded                   # watch logs
```

systemd user services don't inherit DISPLAY from the graphical session.  When facaded spawns a face via posix_spawn, the child gets facaded's environment — no display → no window → silent death.
Fixed with PassEnvironment=DISPLAY WAYLAND_DISPLAY XDG_RUNTIME_DIR in the service file.

### Alternative: facaderade script

For development or systems without systemd, `~/.facaderade` provides
pid-file management:

```bash
~/.facade/facaderade start    # start facaded, write ~/.facade/facaded.pid
~/.facade/facaderade stop     # SIGTERM → wait 2s → SIGKILL
~/.facade/facaderade restart  # stop + start
~/.facade/facaderade status   # check if running
```

## Face Font Configuration

The `[face]` section passes font config to faces via the NEW_SURFACE
message as a facade-kv stylesheet. Faces receive font settings automatically
— they don't read the config file directly.

Supported formats: TrueType (.ttf), OpenType (.otf).

## Logging

All binaries with `FACADE_LOG_FILE` defined log to file only (no stderr).
Without it, logs go to stderr (useful for test binaries).

| Component | Log Location |
|-----------|-------------|
| facaded | `~/.facade/log/facaded.log` |
| groucho | `~/.facade/log/groucho.log` |
| veneer | `~/dev/tmp/veneer-*.log` (per-session) |
| rapture | `~/dev/tmp/rapture-*.log` (per-session) |

```bash
tools/logs.sh              # show all logs
tools/logs.sh facaded      # tail -f facaded
tools/logs.sh --clear      # wipe all
```

## Troubleshooting

### "address already in use"

```bash
systemctl --user stop facaded 2>/dev/null
pkill -x facaded
rm -f $FACADE_HOME/sock/*.sock
```

### "database is locked"

Another facaded instance may be running:

```bash
pgrep -a facaded
```

### Face won't connect

Check facaded log for spawn errors:

```bash
tools/logs.sh facaded
```

### Groucho shows "connection failed"

facaded may not be running. Restart it:

```bash
tools/update.sh
```
