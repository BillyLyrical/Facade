# Masque Configuration

## Config File Location

Masque uses an INI-style config file. Location is resolved in order:

1. `--config <path>` command-line argument
2. `$MASQUE_HOME/config` (if `MASQUE_HOME` is set)
3. `~/.masque/config` (default)

See [install.md](install.md) for `MASQUE_HOME` setup.

## Command-Line Flags

masqued accepts these flags (CLI overrides config file):

| Flag | Description |
|------|-------------|
| `--config <path>` | Config file path |
| `--facade <path>` | Default facade binary (overrides `[facade] default`) |
| `--bind <uri>` | BIND socket URI (overrides `[broker] listen`) |
| `--blueprint <path>` | Default blueprint file (for testing) |
| `--home <path>` | Masque home directory (overrides `MASQUE_HOME` env) |

**Example:**
```sh
masqued --config ./config.ini --facade ./facades/veneer/veneer --bind ./masque.sock
```

## Format

Standard INI format. Lines starting with `#` are comments. Whitespace around `=` is trimmed.

```ini
# This is a comment
[section]
key = value
```

## Sections

### `[broker]`

Core daemon settings. All paths derive from `$MASQUE_HOME` if not set.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `listen` | URI | `unix://$MASQUE_HOME/sock/masqued.sock` | BIND socket — apps connect here |
| `face_listen` | URI | `unix://$MASQUE_HOME/sock/face.sock` | FACE socket — facades connect here |
| `db_path` | path | `$MASQUE_HOME/db/masque.db` | SQLite database for blueprints/facades |
| `blueprint_dir` | path | `$MASQUE_HOME/blueprints` | Directory for blueprint files |

**Example:**
```ini
[broker]
listen = unix:///home/user/.masque/sock/masqued.sock
face_listen = unix:///home/user/.masque/sock/face.sock
db_path = /home/user/.masque/db/masque.db
blueprint_dir = /home/user/.masque/blueprints
```

### `[auth]`

Authentication credentials (optional).

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `login` | string | (none) | Login username |
| `password` | string | (none) | Login password |

**Example:**
```ini
[auth]
login = admin
password = secret
```

### `[prefs]`

Runtime preferences.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `admin` | list | (none) | Comma-separated list of admin app names |

**Example:**
```ini
[prefs]
admin = chieftan, groucho
```

Admin apps can send `CMD_*` messages to modify database state. Regular apps are rejected.

### `[facade]`

Settings for facade renderers (rapture, waxeye, veneer, etc.).

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `default` | string | (none) | Default facade for all sessions (path or DB-registered name) |
| `font` | path | (empty) | Path to TTF/OTF font file |
| `font_size` | int | `14` | Font size in pixels |

**Example:**
```ini
[facade]
default = veneer
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

The `default` key specifies which facade masqued uses for all sessions. Apps
cannot request a specific facade — masqued controls all facade spawning. The
value must be either:
- A valid path to a facade binary (e.g. `/usr/local/bin/veneer`)
- A name registered in the DB via `CMD_ADD_FACADE`

If neither `--facade` CLI flag nor `[facade] default` is set, masqued errors
at startup.

CLI `--facade` overrides config `[facade] default`.

If no font is configured or the path is invalid, facades fall back to the system default font.

### Stylesheet Delivery

The `[facade]` config settings are bundled into the NEW_SURFACE message as a masque-kv stylesheet. This means facades receive the font configuration automatically — they don't need to read the config file directly.

The stylesheet arrives before the widget tree, so facades can apply styles during initial parsing. For facades that support hot-reload (like GTK), masqued can also send MSG_CONFIG at runtime to change stylesheets on the fly.

## Full Example Config

```ini
# ~/.masque/config

[broker]
listen = unix:///home/user/.masque/sock/masqued.sock
face_listen = unix:///home/user/.masque/sock/face.sock
db_path = /home/user/.masque/db/masque.db

[auth]
login = admin
password = changeme

[prefs]
admin = chieftan

[facade]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

## Development Config

For development, set `MASQUE_HOME` to a separate directory:

```bash
export MASQUE_HOME=/home/masque/dev/Masque/tests/tmp/.masque
```

Then create `$MASQUE_HOME/config`:

```ini
[broker]
listen = unix:///home/masque/dev/Masque/tests/tmp/.masque/sock/masqued.sock
face_listen = unix:///home/masque/dev/Masque/tests/tmp/.masque/sock/face.sock
db_path = /home/masque/dev/Masque/tests/tmp/.masque/db/masque.db

[facade]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

## URI Format

Socket URIs use the `unix://` scheme:

```
unix:///path/to/socket.sock
```

The IPC layer strips `unix://` before passing to NNG (which prepends `ipc://` internally).

## Environment Variables

| Variable | Description |
|----------|-------------|
| `MASQUE_HOME` | Base directory for all masque state. Defaults to `~/.masque` |
| `HOME` | Fallback for `MASQUE_HOME` if not set |

## Config API (C)

```c
#include "config.h"

/* Load config (derives from MASQUE_HOME if path is NULL) */
masque_config_t *cfg = config_load(NULL);

/* Access fields directly */
const char *font = cfg->font_path;
int size = cfg->font_size;

/* Or use generic getter */
const char *val = config_get(cfg, "facade", "font");

/* Free when done */
config_free(cfg);

/* Get MASQUE_HOME */
const char *home = masque_home();
```
