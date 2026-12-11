# squiz — minimal facade runtime

## What

squiz is a one-shot C binary that acts as a cut-down specialized facaded.
It reads a `.face` blueprint, spawns a face, sends it the widget tree,
and optionally runs a logic process — handling the full bind protocol for
the logic just like facaded does.

No config. No DB. No multi-session. Just: squiz + face + logic.

```
squiz ──→ face
 │
 └──→ logic ←──→ squiz ←──→ face
```

squiz bridges signals and vars between logic and face, acting as
the session broker for a single app.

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
1. squiz reads .face file into memory
2. facade_parse() → facade_validate() → facade_emit() → binary wire format
3. If -s: read stylesheet file into memory
4. mkdtemp(/tmp/squiz-XXXXXX)
5. Create face server at tmpdir/face.sock
6. Create bind server at tmpdir/bind.sock
7. Set LD_LIBRARY_PATH for child processes
8. posix_spawn face --facaded-socket unix://tmpdir/face.sock --session-id 1
9. Wait for face to connect + send FACE_HELLO
10. Connect to face's app server (URI from FACE_HELLO)
11. Send NEW_SURFACE with tree + optional stylesheet
12. If -l: posix_spawn $LOGIC with args after -- passed through
13. Main loop:
    - Poll bind server for logic connection + HELLO/REGISTER
    - On HELLO: send OK_GET_READY with session_id
    - On REGISTER: send OK_SURFACE with surface_id + face app URI
    - On MSG_FACE_SIGNAL from face → forward as MSG_FACE_SIGNAL to logic
    - On MSG_FACE_VAR from face → forward as MSG_FACE_VAR to logic
    - On MSG_FACE_SIGNAL_SEND from logic → forward to face
    - On MSG_FACE_VAR_SET from logic → forward to face
14. Wait for logic exit, face exit, timeout, or signal
15. If -r: dump logs to stderr
16. Cleanup: kill face + logic, rm tmpdir
```

## Why no facaded

facaded is the full broker: multiple apps, multiple faces, DB, admin.
squiz is the single-app dev harness. Same protocol, same bind/face APIs,
just without the persistence and multiplexing layers.

## Files

- `facade/src/squiz/squiz.c` — main binary
- `facade/src/squiz/Makefile`

## Dependencies

Internal — reuses facaded's own code paths:
- `parse/` — parser + emitter (.face → binary wire format)
- `face/` — face IPC (connect, hello, send tree)
- `com/` — IPC transport (NNG sockets)
- `spawn.c` — fork+exec face process
