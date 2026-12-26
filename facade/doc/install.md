# Facade Installation & Configuration

**Install and build: [`INSTALL`](../../../INSTALL)** is the single source of truth
(packages, sibling clones, `make nng`, `setup.sh` / `update.sh`, verify).

This page is **runtime** configuration: `FACADE_HOME`, INI config, face
registry, systemd, logs, troubleshooting.

Scripts index: [`tools/about.md`](../../../tools/about.md) ·
first window: [`LETS_GET_STARTED.md`](../../../LETS_GET_STARTED.md)

---

## First-run split: setup.sh · facade-wiz · groucho

Batch setup is enough for a working home; the wizard is optional.
Commands: [`INSTALL`](../../../INSTALL) §5–6.

| Layer | When | What |
|-------|------|------|
| **`tools/setup.sh`** | Always (batch truth) | Dirs, create-if-missing config, empty DB, seed `font_types` + faces from `~/bin`, libs, systemd unit. Idempotent. |
| **`apps/facade-wiz/`** (under **squiz**) | Optional, new users | Walks default face, font size, optional style, optional i18n. **No facaded, no systemd, no `[prefs] admin`.** Writes same config/DB, exits. |
| **groucho** / **fonzie** | After facaded is up | Ongoing admin (faces, prefs, `CMD_SET_STYLE`, font types). Never first-boot-only. |

**CSS / styles:** `$FACADE_HOME/faces/<face>/styles/` (per-face package skins,
shipped on install, user-edited in place). Wizard only *picks*
a file name; binding path → (face, app) is `style_prefs` via groucho
`CMD_SET_STYLE` once facaded runs. Global colors stay in config `[face]`.

**Fonts:** setup seeds nine `font_types`. Wizard may set `font_size` only —
full type assignment is fonzie/groucho (`todo/fonts.md`).

**Apps ship `.face` + `.i18n`:** layout is
[`facade/doc/todo/blueprint_install.md`](todo/blueprint_install.md). Wizard does
not replace that path.

---

## Directory Layout

```
~/.facade/                 # FACADE_HOME — all runtime state
  config                  # INI config (preserved across updates)
  db/facade.db            # SQLite database (preserved)
  lib/                    # shared libs — refreshed by update.sh
  log/                    # log files — cleaned by update.sh
  sock/                   # ALL Facade UDS (P1 — see Socket home policy below)
  styles/                 # GTK3/CSS stylesheets for faces
    facade-kv/
    gtk3/
  apps/                   # per-app directories (identity dirs + symlinks)
    groucho/
    facade-wiz/
    fonzie/
    countdown/
  i18n/                   # personal translation overrides (preserved)
```

## Socket home policy

**P1 — One socket root.** Every Facade UDS lives under `$FACADE_HOME/sock/`
(hence under `--home` / `FACADE_HOME`). Never `/tmp`, `$TMPDIR`, or cwd.

| Socket | Name | Owner |
|--------|------|--------|
| BIND (apps → broker) | `facaded.sock` | facaded |
| FACE (faces → broker) | `face.sock` | facaded |
| App channel (app ↔ face) | `<stem>-<session>-<nonce>.sock` | the face |
| squiz pair | `squiz-XXXXXX-{bind,face}.sock` | squiz |

**P2 — Root is the relocatable knob.** `FACADE_HOME` / `facaded --home`
moves sock/ with it. Long-lived pair may be re-pointed
(`[broker] listen` / `face_listen`, `--bind`). No per-face path flag.

**P3 — Faces don't invent paths.** `facade_face_hello(f, "stem")` (or NULL)
composes `unix://$FACADE_HOME/sock/<stem>-<sid>-<nonce>.sock`.
A full URI (`unix://…`, `peer://…`) is used as-is (peer/remote).

**P4 — Unpredictable names + tidy-up.** Nonce is random. **facaded owns
stale-sock cleanup** (3rd-party faces may SIGKILL or skip shutdown):
unlink on face kill (`kill_deadline`), on `FACE_DISCONNECT`, and a startup
sweep of leftover `stem-sid-nonce.sock`. Binder also unlinks a stale path
before bind and on destroy (belt-and-suspenders). Never delete the shared
`sock/` directory.

**P5 — User-only.** `sock/` is mode `0700`. Created 0700 if missing.

**P6 — Tiny override surface.**

| Knob | Moves |
|------|--------|
| `FACADE_HOME` / `--home` | everything incl. sock root |
| `[broker] listen` / `face_listen` / `--bind` | the two broker sockets |
| squiz `-d` | squiz's pair only (default already under sock/) |

Faces are spawned, not user-configured — they get no path override.

squiz already conforms (see `facade/src/squiz/squiz.c`). API:
`facade_face_listen_uri()` / `facade_face_hello()` in
`facade/src/face/face.h`.

**update.sh refreshes:** `~/bin/*`, `~/.facade/lib/*`
**update.sh preserves:** config, DB, blueprints, i18n

---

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

Full reference: [`config.md`](config.md)

---

## Peer / QUIC (multi-host, optional)

Local UDS is the default. Broker↔broker QUIC:

1. **Certs (demo self-signed only):**
   ```bash
   FACADE_HOME=~/.facade tools/quic_certs.sh
   # → ~/.facade/certs/{cert,key}.pem
   ```
2. **Config** — `[transport]` + `[peers]` (see [`config.md`](config.md),
   one-pager [`demo_peer.md`](demo_peer.md)).
   - Non-loopback `quic_listen` **requires** `quic_psk`.
   - `share` empty = nothing crosses (deny-by-default).
3. **Logs** — peer lines in `~/.facade/log/facaded.log`
   ([`debug_logs.md`](debug_logs.md)).

Checks: `./test/quic/test_net.sh` (LAN) · `./test/quic/test_peer.sh` (loopback).
Remote: `tools/deploy.sh user@host` then peer config on **both** hosts.

QUIC **build** (picoquic sibling): [`INSTALL`](../../../INSTALL) §4.

---

## Face registry

Installed **renderers** live in the SQLite `faces` table — not a filesystem scan.

| Column | Meaning |
|--------|---------|
| `id` | Short name on the wire (`veneer`, `flintlock`, …) |
| `path` | Absolute path to the face binary |
| `name` | Display name (often same as `id`) |
| `is_default` | 0/1 — one default row |

```bash
sqlite3 ~/.facade/db/facade.db 'SELECT id, path, is_default FROM faces;'
```

### Add a face

1. **`tools/setup.sh`** — seeds `~/bin/{veneer,flintlock,dandy}` with
   `INSERT OR IGNORE` when the binary exists (dandy is optional/out-of-tree).
   Default set only on first seed.
2. **Admin wire** — `CMD_ADD_FACE` / `facade_bind_cmd_add_face` (admin only).
3. **Groucho → Faces → Scan** — probes a fixed list under `~/bin`.
4. **Direct SQL** — not recommended; prefer the admin API.

After copying a **new** face binary into `~/bin`, run setup again, Scan in
groucho, or `CMD_ADD_FACE` — `update.sh` alone does not insert registry rows.

### Remove a face

- `CMD_REMOVE_FACE` / `facade_bind_cmd_remove_face(b, id)`
- Groucho → Faces → Remove

Does **not** delete the binary. Live surfaces using that face fail on next
spawn/swap until another face is registered.

### List faces (admin tools)

```c
facade_bind_cmd_query_faces(b);   /* CMD_STATE_FACES */
/* reply: u16 count; per row: str id, str path, str name, u8 is_default */
```

Registered faces, not “currently running” processes.

### How spawn resolves a name

`facaded` → `spawn.c` `resolve_face_path()`:

1. Path-like (`/…`, `./…`, `../…`) and executable → use directly.
2. Else `faces` table lookup (`store_face_get`).
3. Else log and fail the surface.

Config `[face] default` is the **startup** default only — not a substitute for
registering alternate faces.

### Registry vs config vs running

| Source | Answers | Not |
|--------|---------|-----|
| `faces` / `CMD_STATE_FACES` | What is **installed** (id → path) | What is running now |
| Config `[face] default` / `--face` | Face when no other choice | Full list |
| Live `m->faces[]` / surfaces | Face processes **up** | Everything on disk |

Blueprints are separate — [`todo/blueprint_install.md`](todo/blueprint_install.md),
[`LETS_GET_STARTED.md`](../../../LETS_GET_STARTED.md) §2. Do not store renderer
binaries in blueprint dirs.

---

## Production Setup (Remote Machine)

```bash
tools/update.sh                     # build locally first (INSTALL)
tools/deploy.sh user@remote-host    # ship binaries + libs

# Or manual
scp ~/bin/* user@remote:~/bin/
scp ~/.facade/lib/libfacade-*.so user@remote:~/.facade/lib/
ssh user@remote tools/setup.sh
ssh user@remote tools/update.sh
```

**After deploy (peer):** `[transport]` + `[peers]` on each host —
[`demo_peer.md`](demo_peer.md). Planned `tools/demo_remote.sh` not written yet;
see header of `tools/deploy.sh`.

---

## Systemd

`setup.sh` installs a user service:

```bash
systemctl --user enable --now facaded
systemctl --user status facaded
systemctl --user restart facaded
tools/logs.sh facaded
```

User services do not inherit `DISPLAY` from the graphical session. Faces spawned
via posix_spawn get facaded’s environment — no display → silent death. Service
file sets `PassEnvironment=DISPLAY WAYLAND_DISPLAY XDG_RUNTIME_DIR`.

### Alternative: facaderade

No systemd? `~/.facade/facaderade` (pid file):

```bash
~/.facade/facaderade start|stop|restart|status
```

---

## Face Font Configuration

`[face]` is passed to faces on NEW_SURFACE as a facade-kv stylesheet — faces
do not read the config file directly. Formats: `.ttf`, `.otf`.

---

## Logging

Apps and faces write `$FACADE_HOME/log/<name>.log` — one file per process.
CLI tools log to stderr. Level is runtime (default warn); policy:
[`logging.md`](logging.md).

| Component | Log |
|-----------|-----|
| facaded | `~/.facade/log/facaded.log` |
| groucho | `~/.facade/log/groucho.log` |
| veneer | `~/.facade/log/veneer.log` |

```bash
tools/logs.sh              # all logs
tools/logs.sh facaded      # tail -f facaded
tools/logs.sh --clear      # wipe all
```

---

## Troubleshooting

### "address already in use"

```bash
systemctl --user stop facaded 2>/dev/null
pkill -x facaded
rm -f $FACADE_HOME/sock/*.sock
```

### "database is locked"

```bash
pgrep -a facaded
```

### Face won't connect

```bash
tools/logs.sh facaded
```

### Groucho shows "connection failed"

```bash
tools/update.sh
```
