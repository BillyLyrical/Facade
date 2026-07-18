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
- wxWidgets (waxeye face) — built from source

**Optional:**
- `libmagickwand-dev` — fonzie app (image processing)

## Quick Setup

```bash
tools/setup.sh         # first-time: create dirs, config, DB, systemd service
tools/update.sh        # build + install everything + restart
```

That's it. `update.sh` handles the full cycle: stop running processes, rebuild
all binaries, install libs to `~/.facade/lib/`, install binaries to `~/bin/`,
clean stale logs, and restart facaded.

`setup.sh` also bootstraps the groucho admin app:
- Seeds veneer/rapture faces in DB
- Registers groucho blueprint with veneer as default face
- Creates `~/.facade/apps/groucho` symlink to the identity directory

See `tools/about.md` for all available scripts.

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
    groucho/              # admin app
      admin-v0.1.facade   # blueprint files (by extension)
    fonzie/               # font selector app
      fonzie.facade
    countdown/            # timer app
      countdown.facade
  i18n/                   # personal translation overrides (preserved)
```

**What update.sh refreshes:** `~/bin/*`, `~/.facade/lib/*`
**What update.sh preserves:** config, DB, blueprints, i18n

## Scripts

| Script | Purpose |
|--------|---------|
| `tools/setup.sh` | First-time environment: dirs, config, DB schema, systemd |
| `tools/update.sh` | Stop, rebuild, install, restart |
| `tools/clean.sh` | Remove build artifacts and stale logs |
| `tools/logs.sh` | View or clear log files |
| `tools/i18n.sh` | Polyglot wrapper: index, list, import, zip |
| `tools/test.sh` | Run test suites |
| `tools/deploy.sh` | Deploy to remote machine via rsync/ssh |

Full docs: `tools/about.md`

## FACADE_HOME

All paths derive from `$FACADE_HOME`. Defaults to `~/.facade`.

```bash
# Dev mode
export FACADE_HOME=/home/masque/dev/Facade/tests/tmp/.facade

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
