# Masque Installation & Configuration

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
| `[facade` | `font`, `font_size` | Default font for facade renderers |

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
../../bin/masqued
```

## Production Setup

### 1. Create production directory

```bash
mkdir -p ~/.masque/{sock,db,log}
```

### 2. Create config

```ini
# ~/.masque/config
[broker]
listen = unix://~/.masque/sock/broker.sock
face_listen = unix://~/.masque/sock/face.sock
db_path = ~/.masque/db/broker.db

[facade]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

### 3. Install binaries

```bash
cp bin/masqued /usr/local/bin/
cp src/face/libmasque-face.so /usr/local/lib/
cp src/bind/libmasque-bind.so /usr/local/lib/
ldconfig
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
