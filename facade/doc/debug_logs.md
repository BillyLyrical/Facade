# Debug logs — how-to

> **Policy lives in [`logging.md`](logging.md).** This file is only the
> developer recipe: where lines land, how to look at them, how to turn the
> level up. Do not treat this document as the contract.

## What these are

Freeform text lines from `log_error` / `log_warn` / `log_info` / `log_debug` /
`log_trace` (and the `log_ipc` / `log_ops` / `log_db` channels). They answer:

> *What is this process doing right now?*

Not a session recording. No JSONL, no playback schema.

## Line format

```text
2026-12-13T16:39:01.123 INF [pid] file:line: msg
2026-12-13T16:39:01.123 INF [pid s2] file:line: msg   (after log_set_session)
```

| Piece | Meaning |
|-------|---------|
| Timestamp | Wall-clock local, ms — order events across per-process files |
| Level tag | `ERR` / `WRN` / `INF` / `DBG` / `TRC` (+ `IPC` / `OPS` / `DB` channels) |
| `[pid]` | Process id (distinguishes restarts when a file is appended) |
| `[pid sN]` | Session id when set |

## Where lines land

`$FACADE_HOME/log/<name>.log` — one file per process name. Apps and faces
write files, never stderr. CLI tools (`facade-ctl`, squiz, …) log to stderr.

```bash
tools/logs.sh              # last 20 lines of each $FACADE_HOME/log/*.log
tools/logs.sh facaded      # tail -f facaded
tools/logs.sh --clear      # delete $FACADE_HOME/log/*
```

Tests write under `test/<name>/log/` (`FACADE_LOG_TESTING` builds).

## Level — runtime, not compile-time

Built-in default **2 (warn)**: the demo is quiet with zero configuration.

The level lives in `broker.db` (`log_policy` table, `global` row). facaded
owns it and live-pushes the value — apps on HELLO, faces at spawn. Raise it
for a debugging session:

```bash
sqlite3 ~/.facade/db/broker.db "UPDATE log_policy SET level=4 WHERE target='global'"
```

…then reconnect the app or respawn the face. Or use the admin path
(`CMD_SET_LOG` via groucho) to change it live and push to connected apps.

`FACADE_LOG_TESTING` builds default to **4**, so unit-test breadcrumbs work
with no DB and no broker.

Channels (`IPC`/`OPS`/`DB`) are debug-grade: they emit only at level ≥ 4.
Their tag stays in the line for grep. There is no compile-time channel switch.

## Implementation

| Path | Role |
|------|------|
| [`facade/doc/logging.md`](logging.md) | **Policy** — path rule, level, growth, ownership |
| `facade/src/log/` | `libfacade-log.so` — the one log leaf |
| `facade/src/log.h` | The only public surface (macros + `facade_log_*`) |
| `tools/logs.sh` | Tail / clear |

## Good for / not good for

**Good:** "Did facaded SPAWN the face?", live `tail -f`, post-mortem of a
crash or stuck replace, correlating broker lifecycle with face/app activity.

**Not good:** one-file session story, playback, stable machine schema,
per-session opt-in recording. Those are journal territory
([`todo/journal.md`](todo/journal.md)) — separate, planned, not this.

## Never unlink open log files

A process holding a log fd follows the inode, not the path. Deleting the file
while it's open orphans the inode and new logs never appear. Use
`tools/logs.sh --clear` between runs, never mid-run.
