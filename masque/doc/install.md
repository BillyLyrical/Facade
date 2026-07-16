# Masque Installation & Configuration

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
| `libsqlite3-dev` | masqued | database (`sqlite3.h`) |
| `libssl-dev` | masqued | TLS/QUIC (`libssl`, `libcrypto`) |
| `libgtk-3-dev` | veneer | GTK3 facade |
| `libcmark-dev` | veneer | CommonMark/Markdown widget |

**Vendored (no system install needed):**
- NNG (IPC transport) — `nng/`
- picoquic (QUIC transport) — `picoquic/`
- Clay + raylib (rapture facade) — `facades/rapture/`
- wxWidgets (waxeye facade) — built from source

**Optional:**
- `libmagickwand-dev` — fonzie app (image processing)

## Quick Setup

```bash
tools/setup.sh         # first-time: create dirs, config, DB, systemd service
tools/update.sh        # build + install everything + restart
```

That's it. `update.sh` handles the full cycle: stop running processes, rebuild
all binaries, install libs to `~/.masque/lib/`, install binaries to `~/bin/`,
clean stale logs, and restart masqued.

`setup.sh` also bootstraps the groucho admin app:
- Seeds veneer/rapture facades in DB
- Registers groucho blueprint with veneer as default facade
- Creates `~/.masque/apps/groucho` symlink to the identity directory

See `tools/about.md` for all available scripts.

## Directory Layout

```
~/.masque/                 # MASQUE_HOME — all runtime state
  config                  # INI config (preserved across updates)
  db/masque.db            # SQLite database (preserved)
  lib/                    # shared libs — refreshed by update.sh
  log/                    # log files — cleaned by update.sh
  sock/                   # IPC sockets (created at runtime)
  styles/                 # GTK3/CSS stylesheets for facades
    masque-kv/            # generic key=value stylesheets
    gtk3/                 # GTK CSS stylesheets
  apps/                   # per-app directories
    groucho/              # admin app
      admin-v0.1.masque   # blueprint files (by extension)
    fonzie/               # font selector app
      fonzie.masque
    countdown/            # timer app
      countdown.masque
  i18n/                   # personal translation overrides (preserved)
```

**What update.sh refreshes:** `~/bin/*`, `~/.masque/lib/*`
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

## MASQUE_HOME

All paths derive from `$MASQUE_HOME`. Defaults to `~/.masque`.

```bash
# Dev mode
export MASQUE_HOME=/home/masque/dev/Masque/tests/tmp/.masque

# Production (default)
unset MASQUE_HOME
```

## Configuration

`$MASQUE_HOME/config` — INI format. Created by `setup.sh` if missing.

```ini
[broker]
listen = unix:///home/user/.masque/sock/masqued.sock
face_listen = unix:///home/user/.masque/sock/face.sock
db_path = /home/user/.masque/db/masque.db
blueprint_dir = /home/user/.masque/apps

[prefs]
admin = groucho

[facade]
default = /home/user/bin/veneer
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

Full reference: `masque/doc/config.md`

## Production Setup (Remote Machine)

```bash
# From dev machine
tools/update.sh                     # build locally first
tools/deploy.sh user@remote-host    # ship binaries + libs

# Or manual
scp ~/bin/* user@remote:~/bin/
scp ~/.masque/lib/libmasque-*.so user@remote:~/.masque/lib/
ssh user@remote tools/setup.sh
ssh user@remote tools/update.sh
```

## Systemd

`setup.sh` installs a user service:

```bash
systemctl --user enable --now masqued   # start + boot
systemctl --user status masqued         # check
systemctl --user restart masqued        # restart
tools/logs.sh masqued                   # watch logs
```

systemd user services don't inherit DISPLAY from the graphical session.  When masqued spawns a facade via posix_spawn, the child gets masqued's environment — no display → no window → silent death.
Fixed with PassEnvironment=DISPLAY WAYLAND_DISPLAY XDG_RUNTIME_DIR in the service file.

### Alternative: masquerade script

For development or systems without systemd, `~/.masquerade` provides
pid-file management:

```bash
~/.masque/masquerade start    # start masqued, write ~/.masque/masqued.pid
~/.masque/masquerade stop     # SIGTERM → wait 2s → SIGKILL
~/.masque/masquerade restart  # stop + start
~/.masque/masquerade status   # check if running
```

## Facade Font Configuration

The `[facade]` section passes font config to facades via the NEW_SURFACE
message as a masque-kv stylesheet. Facades receive font settings automatically
— they don't read the config file directly.

Supported formats: TrueType (.ttf), OpenType (.otf).

## Logging

All binaries with `MASQUE_LOG_FILE` defined log to file only (no stderr).
Without it, logs go to stderr (useful for test binaries).

| Component | Log Location |
|-----------|-------------|
| masqued | `~/.masque/log/masqued.log` |
| groucho | `~/.masque/log/groucho.log` |
| veneer | `~/dev/tmp/veneer-*.log` (per-session) |
| rapture | `~/dev/tmp/rapture-*.log` (per-session) |

```bash
tools/logs.sh              # show all logs
tools/logs.sh masqued      # tail -f masqued
tools/logs.sh --clear      # wipe all
```

## Troubleshooting

### "address already in use"

```bash
systemctl --user stop masqued 2>/dev/null
pkill -x masqued
rm -f $MASQUE_HOME/sock/*.sock
```

### "database is locked"

Another masqued instance may be running:

```bash
pgrep -a masqued
```

### Facade won't connect

Check masqued log for spawn errors:

```bash
tools/logs.sh masqued
```

### Groucho shows "connection failed"

masqued may not be running. Restart it:

```bash
tools/update.sh
```
