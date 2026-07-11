# Masque Installation & Configuration

## Quick Setup

Run `setup.sh` from the repo root to create `~/.masque/` with default config:

```bash
./setup.sh
```

Or specify a custom home:

```bash
MASQUE_HOME=/path/to/my/.masque ./setup.sh
```

## Directory Structure

Masque uses a `$MASQUE_HOME` directory for all runtime state. This keeps dev and production environments separate.

```
$MASQUE_HOME/
  config          # INI configuration file
  sock/           # Unix domain sockets
    broker.sock   # BIND socket (apps connect here)
    face.sock     # FACE socket (facades connect here)
  db/             # SQLite database
    broker.db     # Blueprint/facade registry
  log/            # Log files
    masqued.log   # Daemon log
  lib/            # Shared libraries (optional)
  blueprints/     # Blueprint files (optional)
```

## Environment Variable: MASQUE_HOME

All paths derive from `MASQUE_HOME`. If not set, defaults to `~/.masque`.

```bash
# Development
export MASQUE_HOME=/home/masque/dev/Masque/tmp/.masque

# Production (default)
unset MASQUE_HOME   # uses ~/.masque
```

### Switching Environments

```bash
# Start dev masqued
export MASQUE_HOME=/home/masque/dev/Masque/tmp/.masque
masqued

# Start production masqued
unset MASQUE_HOME
masqued

# Or explicitly
MASQUE_HOME=/home/masque/.masque masqued
```

### Shell Setup

Add to `~/.bashrc` or `~/.zshrc`:

```bash
# Masque dev environment
alias masque-dev='export MASQUE_HOME=/home/masque/dev/Masque/tmp/.masque'
alias masque-prod='unset MASQUE_HOME'
```

## Configuration File

Location: `$MASQUE_HOME/config`

```ini
[broker]
listen = unix:///path/to/broker.sock
face_listen = unix:///path/to/face.sock
db_path = /path/to/broker.db
blueprint_dir = /path/to/blueprints

[auth]
login = admin
password = secret

[prefs]
admin = app1, app2

[facade]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

### Sections

| Section | Keys | Description |
|---------|------|-------------|
| `[broker]` | `listen`, `face_listen`, `db_path`, `blueprint_dir` | Socket and database paths |
| `[auth]` | `login`, `password` | Authentication credentials |
| `[prefs]` | `admin` | Comma-separated list of admin apps |
| `[facade]` | `default`, `font`, `font_size` | Default facade and font settings |

### Defaults

If a key is not set, defaults are derived from `$MASQUE_HOME`:

| Key | Default |
|-----|---------|
| `listen` | `unix://$MASQUE_HOME/sock/broker.sock` |
| `face_listen` | `unix://$MASQUE_HOME/sock/face.sock` |
| `db_path` | `$MASQUE_HOME/db/broker.db` |
| `blueprint_dir` | `$MASQUE_HOME/blueprints` |
| `font_size` | `14` |

## Development Setup

### 1. Create dev directory

```bash
mkdir -p dev/Masque/tmp/.masque/{sock,db,log,lib}
```

### 2. Create dev config

```ini
# dev/Masque/tmp/.masque/config
[broker]
listen = unix:///home/masque/dev/Masque/tmp/.masque/sock/broker.sock
face_listen = unix:///home/masque/dev/Masque/tmp/.masque/sock/face.sock
db_path = /home/masque/dev/Masque/tmp/.masque/db/broker.db

[facade]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

### 3. Set environment

```bash
export MASQUE_HOME=/home/masque/dev/Masque/tmp/.masque
```

### 4. Build and run

```bash
cd dev/Masque/masque/src/masqued && make
../../bin/masqued --facade ../../facades/veneer/veneer
```

Or use the dev config (which has `[facade] default` set):

```bash
export MASQUE_HOME=/home/masque/dev/Masque/tmp/.masque
../../bin/masqued
```

## Production Setup

### 1. Run setup.sh

```bash
./setup.sh
```

This creates `~/.masque/` with config, directories, DB schema, and installs libs.

### 2. Install binaries

```bash
mkdir -p ~/bin
cp bin/masqued ~/bin/
cp facades/veneer/veneer ~/bin/
cp facades/rapture/rapture ~/bin/
cp apps/groucho/groucho ~/bin/
cp masque/src/polyglot/polyglot ~/bin/
cp apps/groucho/groucho-admin-v0.1.blueprint ~/.masque/blueprints/
```

Binaries use RPATH (`~/.masque/lib`) — no `LD_LIBRARY_PATH` needed.

### 3. Import translations

```bash
polyglot index --i18n-dir ~/.masque/i18n/
polyglot import --dir ~/.masque/i18n/
```

Or interactively pick languages:

```bash
polyglot import
```

### 3. Install systemd service

```bash
mkdir -p ~/.config/systemd/user
cp masque/masqued.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now masqued
```

To auto-start on boot (not just login):

```bash
loginctl enable-linger $USER
```

### 4. Manage the daemon

```bash
systemctl --user status masqued    # check status
systemctl --user restart masqued   # restart
systemctl --user stop masqued      # stop
journalctl --user -u masqued       # view logs
```

### Manual start (alternative)

```bash
~/bin/masqued &
```

## Facade Font Configuration

Facades read the font path from the `[facade]` section of the config. The font is passed to the facade via the INIT message or read directly from config.

### Supported Font Formats

- TrueType (.ttf)
- OpenType (.otf)
- Web fonts (.woff, .woff2) — via Raylib

### Font Fallback

If no font is configured or the path is invalid, facades fall back to the system default font.

## Troubleshooting

### "address already in use"

Sockets from a previous run may still exist. Clean up:

```bash
rm -f $MASQUE_HOME/sock/*.sock
```

### "database is locked"

Another masqued instance may be running. Check:

```bash
ps aux | grep masqued
```

### Config not found

Ensure `MASQUE_HOME` is set and the config file exists:

```bash
echo $MASQUE_HOME
ls -la $MASQUE_HOME/config
```
