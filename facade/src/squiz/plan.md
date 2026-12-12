# squiz — minimal facade runtime

## What

squiz is a one-shot C binary: a **policy shell over `libfacade-broker`**.
It reads a `.face` blueprint, names a face binary, and optionally runs a
logic process. Mechanism (parse/emit, surface SM, FACE_HELLO/NEW_SURFACE/
OK_SURFACE handshake, var bridge) lives in the lib — the same code facaded
hosts. squiz only supplies paths and files through `facade_broker_ops_t`.

No config. No DB. No multi-session. Just: squiz + face + logic.

```
squiz ──(facade_broker_ops_t)──→ libfacade-broker ──→ face
                                      ↑
                                    logic
```

Preview mode (`-b` without `-l`) connects an in-process `libfacade-bind`
client so REGISTER still runs the real mechanism.

## Usage

```
squiz -f <face> -b <blueprint.face> [-l <logic>] [-s <style.face-kv>] [-i <lang>] [-t <timeout_ms>] [-r] [--lint] [--show-stylesheets] [-- <logic-args...>]
```

Every path is explicit. No defaults, no config, no DB lookups.

| Flag | Required | Description |
|------|----------|-------------|
| `-f` | yes | Face binary path |
| `-b` | yes | `.face` blueprint file path |
| `-l` | no | Logic binary path (omit for preview mode) |
| `-s` | no | facade-kv stylesheet file (font, colors) |
| `-i` | no | i18n language (`~/.facade/i18n/<lang>.i18n`) |
| `-t` | no | Timeout in ms (omit to wait forever) |
| `-r` | no | Report: tail/snapshot logs on exit |

Everything after `--` is passed through to the logic binary as-is.

### Signals

| Signal | Action |
|--------|--------|
| `SIGINT` / `SIGTERM` | Shutdown (kill children, cleanup tmpdir) |
| `SIGHUP` | **Reload inputs:** re-read `-b` / `-s` / `-i`, `CLOSE` + `NEW_SURFACE` to the live face. Does **not** respawn `-f`. If logic registered, `FACE_READY` → `OK_SURFACE(HOT_RELOAD)`. |

```bash
kill -HUP "$(pgrep -x squiz)"   # after editing the .face / style / i18n
```

Examples:
```
squiz -f rapture -b myapp.face -l ./mylogic
squiz -f veneer -b myapp.face -s theme.face-kv -t 5000
squiz -f rapture -b myapp.face -l ./mylogic -s theme.face-kv -r -- --port 8080
```

## Flow

```
1. CLI parse; --show-stylesheets / --lint exit here (parse/validate/lint)
2. mkdtemp(/tmp/squiz-XXXXXX)
3. facade_broker_config: bind+face uris in tmpdir, ops = file policy
     resolve_blueprint   → re-read -b (SIGHUP-safe)
     resolve_stylesheet  → re-read -s
     apply_i18n          → facade_translate + ~/.facade/i18n/<lang>.i18n
     resolve_face        → -f path
     spawn_face          → posix_spawn (env is ours)
4. facade_broker_create + start
5. If -l: setenv FACADE_BROKER_URI, spawn logic
   Else:  libfacade-bind client HELLO + REGISTER("main")  [preview]
6. Pump facade_broker_poll until logic exit / timeout / signal
   SIGHUP → re-read i18n + facade_broker_reload_surface(1)
7. Cleanup: quit/kill children, facade_broker_stop/free, rm tmpdir
```

## Why no facaded

facaded is the full broker: multiple apps, multiple faces, DB, admin.
squiz is the single-app dev harness. Same mechanism (`libfacade-broker`),
just without the persistence and multiplexing layers.

## Files

- `facade/src/squiz/squiz.c` — policy shell (CLI + ops)
- `facade/src/squiz/Makefile`

## Dependencies

- `libfacade-broker.so` — mechanism (parse/emit/SM/handshake)
- `libfacade-bind.so` — in-process preview app
- `parse/` — lint mode only (not exported by the .so)
- `com/` — log + ipc (host-side copies; hidden in the .so)
