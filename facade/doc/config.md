# Facade Configuration

## Config File Location

Facade uses an INI-style config file. Location is resolved in order:

1. `--config <path>` command-line argument
2. `$FACADE_HOME/config` (if `FACADE_HOME` is set)
3. `~/.facade/config` (default)

See [install.md](install.md) for `FACADE_HOME` setup.

## Command-Line Flags

facaded accepts these flags (CLI overrides config file):

| Flag | Description |
|------|-------------|
| `--config <path>` | Config file path |
| `--face <path>` | Default face binary (overrides `[face] default`) |
| `--bind <uri>` | BIND socket URI (overrides `[broker] listen`) |
| `--blueprint <path>` | Default blueprint file (for testing) |
| `--home <path>` | Facade home directory (overrides `FACADE_HOME` env) |
| `--quic-listen <uri>` | QUIC listener URI (overrides `[transport] quic_listen`) |
| `--quic-cert <path>` | TLS certificate for QUIC |
| `--quic-key <path>` | TLS private key for QUIC |
| `--quic-psk <key>` | Pre-shared key for QUIC auth |

**Example:**
```sh
facaded --config ./config.ini --face ./faces/veneer/veneer --bind ./facade.sock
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

Core daemon settings. All paths derive from `$FACADE_HOME` if not set.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `listen` | URI | `unix://$FACADE_HOME/sock/facaded.sock` | BIND socket — apps connect here |
| `face_listen` | URI | `unix://$FACADE_HOME/sock/face.sock` | FACE socket — faces connect here |
| `db_path` | path | `$FACADE_HOME/db/facade.db` | SQLite database for blueprints/faces |
| `blueprint_dir` | path | `$FACADE_HOME/apps` | Base directory for per-app identity dirs |

**Example:**
```ini
[broker]
listen = unix:///home/user/.facade/sock/facaded.sock
face_listen = unix:///home/user/.facade/sock/face.sock
db_path = /home/user/.facade/db/facade.db
blueprint_dir = /home/user/.facade/apps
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

### `[face]`

Settings for face renderers (veneer, flintlock, dandy, etc.).

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `default` | string | (none) | Default face for all sessions (path or DB-registered name) |
| `font` | path | (empty) | Path to TTF/OTF font file |
| `font_size` | int | `14` | Font size in pixels |

**Example:**
```ini
[face]
default = veneer
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

The `default` key specifies which face facaded uses for all sessions. Apps
cannot request a specific face — facaded controls all face spawning. The
value must be either:
- A valid path to a face binary (e.g. `/usr/local/bin/veneer`)
- A name registered in the DB `faces` table (via `CMD_ADD_FACE` / setup seed)

This is only the **startup** default. The full list of installed renderers
lives in the `faces` table — how to add, remove, and query them is in
[`install.md` → Face registry](install.md#face-registry).

If neither `--face` CLI flag nor `[face] default` is set, facaded errors
at startup.

CLI `--face` overrides config `[face] default`.

If no font is configured or the path is invalid, faces fall back to the system default font.

### Stylesheet Delivery

The `[face]` config settings are bundled into the NEW_SURFACE message as a facade-kv stylesheet. This means faces receive the font configuration automatically — they don't need to read the config file directly.

The stylesheet arrives before the widget tree, so faces can apply styles during initial parsing. For faces that support hot-reload (like GTK), facaded can also send CMD_CONFIG at runtime to change stylesheets on the fly.

### `[transport]` (QUIC peer link)

Opt-in broker↔broker QUIC. Clients (apps/faces/ctl) never use these URIs.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `quic_listen` | URI | (none) | Accept inbound peer brokers. **Non-loopback host requires `quic_psk`** or facaded refuses to start (deny-by-default). |
| `quic_cert` | path | (none) | TLS cert PEM for the QUIC listener |
| `quic_key` | path | (none) | TLS key PEM for the QUIC listener |
| `quic_psk` | string | (empty) | Shared secret on peer HELLO. Empty → inbound HELLO rejected and outbound `[peers]` dial refused. **Required for any non-loopback `quic_listen`.** |

Demo certs: `FACADE_HOME=… tools/quic_certs.sh` → `$FACADE_HOME/certs/` (self-signed; not production). One-pager: [`demo_peer.md`](demo_peer.md). Full topology/auth: [`network.md`](network.md).

**Example (listen side):**
```ini
[transport]
quic_listen = quic://192.168.1.11:4433
quic_cert = /home/user/.facade/certs/cert.pem
quic_key = /home/user/.facade/certs/key.pem
quic_psk = change-me-demo-psk
```

### `[peers]` (outbound / share policy)

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `peer` | URI (repeatable) | (none) | Broker dial targets, e.g. `quic://host-b:4433`. Comma-joined when repeated. No discovery — config only. |
| `share` | list | (empty = **deny all**) | App names allowed to cross (`hello` or `*`). Empty on the **app side** → session stays local. Empty on the **listen side** → inbound `NEW_SURFACE` rejected. |

**Example (dial side):**
```ini
[peers]
peer = quic://192.168.1.11:4433
share = hello
```

Admin allowlist stays in `[prefs] admin` (empty = deny all admin). Peer sessions are never admin.

## Full Example Config

```ini
# ~/.facade/config

[broker]
listen = unix:///home/user/.facade/sock/facaded.sock
face_listen = unix:///home/user/.facade/sock/face.sock
db_path = /home/user/.facade/db/facade.db

[auth]
login = admin
password = changeme

[prefs]
admin = chieftan

[face]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14

# Peer link (optional — see demo_peer.md / network.md)
# [transport]
# quic_listen = quic://192.168.1.11:4433
# quic_cert = /home/user/.facade/certs/cert.pem
# quic_key = /home/user/.facade/certs/key.pem
# quic_psk = change-me-demo-psk
# [peers]
# peer = quic://other-host:4433
# share = hello
```

## Development Config

For development, set `FACADE_HOME` to a separate directory:

```bash
export FACADE_HOME=/home/clam/dev/Facade/tests/tmp/.face
```

Then create `$FACADE_HOME/config`:

```ini
[broker]
listen = unix:///home/clam/dev/Facade/tests/tmp/.facade/sock/facaded.sock
face_listen = unix:///home/clam/dev/Facade/tests/tmp/.facade/sock/face.sock
db_path = /home/clam/dev/Facade/tests/tmp/.facade/db/facade.db

[face]
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
```

## URI Format

Socket URIs use the `unix://` scheme for local IPC:

```
unix:///path/to/socket.sock
```

**Socket home policy:** all Facade UDS default under `$FACADE_HOME/sock/`
(`facaded.sock`, `face.sock`, app-channel `<stem>-<sid>-<nonce>.sock`).
See [`install.md`](install.md) → *Socket home policy*. Do not point local
listen URIs at `/tmp` — namespace- and squat-prone. `--bind` /
`[broker] listen` may relocate the broker pair; the app-channel path is
composed by the face library.

The IPC layer strips `unix://` before passing to NNG (which prepends `ipc://` internally).

Peer QUIC URIs use `quic://host:port` (see `[transport]` / `[peers]` above).  
`tcp://` and `ssh://` are **not** implemented as peer schemes today (see [`network.md`](network.md)).

## Environment Variables

| Variable | Description |
|----------|-------------|
| `FACADE_HOME` | Base directory for all facade state. Defaults to `~/.facade` |
| `HOME` | Fallback for `FACADE_HOME` if not set |

## Config API (C)

```c
#include "config.h"

/* Load config (derives from FACADE_HOME if path is NULL) */
facade_config_t *cfg = config_load(NULL);

/* Access fields directly */
const char *font = cfg->font_path;
int size = cfg->font_size;

/* Or use generic getter */
const char *val = config_get(cfg, "face", "font");

/* Free when done */
config_free(cfg);

/* Get FACADE_HOME */
const char *home = facade_home();
```
