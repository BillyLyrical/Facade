# squiz — minimal masque runtime

## What

squiz is a one-shot C binary that acts as a cut-down specialized masqued.
It reads a `.masque` blueprint, spawns a facade, sends it the widget tree,
and optionally runs a logic process — handling the full bind protocol for
the logic just like masqued does.

No config. No DB. No multi-session. Just: squiz + facade + logic.

```
squiz ──→ facade
 │
 └──→ logic ←──→ squiz ←──→ facade
```

squiz bridges signals and vars between logic and facade, acting as
the session broker for a single app.

## Usage

```
squiz -f <facade> -b <blueprint.masque> [-l <logic>] [-s <style.masque-kv>] [-t <timeout_ms>] [-r] [-- <logic-args...>]
```

Every path is explicit. No defaults, no config, no DB lookups.

| Flag | Required | Description |
|------|----------|-------------|
| `-f` | yes | Facade binary path |
| `-b` | yes | `.masque` blueprint file path |
| `-l` | no | Logic binary path (omit for preview mode) |
| `-s` | no | masque-kv stylesheet file (font, colors) |
| `-t` | no | Timeout in ms (omit to wait forever) |
| `-r` | no | Report: tail/snapshot logs on exit |

Everything after `--` is passed through to the logic binary as-is.

Examples:
```
squiz -f rapture -b myapp.masque -l ./mylogic
squiz -f veneer -b myapp.masque -s theme.masque-kv -t 5000
squiz -f rapture -b myapp.masque -l ./mylogic -s theme.masque-kv -r -- --port 8080
```

## Flow

```
1. squiz reads .masque file into memory
2. masque_parse() → masque_validate() → masque_emit() → binary wire format
3. If -s: read stylesheet file into memory
4. mkdtemp(/tmp/squiz-XXXXXX)
5. Create face server at tmpdir/face.sock
6. Create bind server at tmpdir/bind.sock
7. Set LD_LIBRARY_PATH for child processes
8. posix_spawn facade --masqued-socket unix://tmpdir/face.sock --session-id 1
9. Wait for facade to connect + send FACE_HELLO
10. Connect to facade's app server (URI from FACE_HELLO)
11. Send NEW_SURFACE with tree + optional stylesheet
12. If -l: posix_spawn $LOGIC with args after -- passed through
13. Main loop:
    - Poll bind server for logic connection + HELLO/REGISTER
    - On HELLO: send OK_GET_READY with session_id
    - On REGISTER: send OK_SURFACE with surface_id + facade app URI
    - On MSG_FACE_SIGNAL from facade → forward as MSG_FACE_SIGNAL to logic
    - On MSG_FACE_VAR from facade → forward as MSG_FACE_VAR to logic
    - On MSG_FACE_SIGNAL_SEND from logic → forward to facade
    - On MSG_FACE_VAR_SET from logic → forward to facade
14. Wait for logic exit, facade exit, timeout, or signal
15. If -r: dump logs to stderr
16. Cleanup: kill facade + logic, rm tmpdir
```

## Why no masqued

masqued is the full broker: multiple apps, multiple facades, DB, admin.
squiz is the single-app dev harness. Same protocol, same bind/face APIs,
just without the persistence and multiplexing layers.

## Files

- `masque/src/squiz/squiz.c` — main binary
- `masque/src/squiz/Makefile`

## Dependencies

Internal — reuses masqued's own code paths:
- `parse/` — parser + emitter (.masque → binary wire format)
- `face/` — face IPC (connect, hello, send tree)
- `com/` — IPC transport (NNG sockets)
- `spawn.c` — fork+exec facade process
