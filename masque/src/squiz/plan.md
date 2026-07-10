# squiz — minimal masque runtime

## What

squiz is a one-shot C binary that reads a `.masque` blueprint, spawns a
facade, sends it the widget tree, and optionally spawns a logic process.

No masqued. No config. No DB. Just: squiz + facade + logic.

squiz reuses masqued's internal code paths but strips away the daemon loop,
multi-session multiplexing, store, admin protocol. Same pipeline, single shot.

```
squiz ──→ facade
 │
 └──→ logic ──→ facade   (logic connects directly to facade)
```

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
4. MASQUE_HOME = mktemp -d /tmp/squiz-XXXXXX
5. fork+exec facade --listen $MASQUE_HOME/face.sock
6. squiz connects to facade via face IPC
7. Send FACE_HELLO with listen URI
8. squiz disconnects (tree is delivered, squiz is done with face)
9. If -l: fork+exec $LOGIC with MASQUE_HOME set, args after -- passed through
   Logic derives URI from MASQUE_HOME, connects to facade directly
10. squiz waits for logic exit, facade close, timeout, or signal
11. If -r: dump squiz/facade/logic logs to stderr
12. Cleanup: kill facade + logic, rm tmpdir
```

## Why no masqued

masqued is the full broker: multiple apps, multiple facades, DB, admin.
squiz is the single-app dev harness. Old squiz (v1/v2) worked the same way.

## Files

- `masque/src/squiz/squiz.c` — main binary
- `masque/src/squiz/Makefile`

## Dependencies

Internal — reuses masqued's own code paths:
- `parse/` — parser + emitter (.masque → binary wire format)
- `face/` — face IPC (connect, hello, send tree)
- `com/` — IPC transport (NNG sockets)
- `spawn.c` — fork+exec facade process
