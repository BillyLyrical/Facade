# Debug logs

> Status: **Current regime** (as of 2026-12-15)  
> Audience: developers debugging Facade; operators reading `~/.facade/log/`  
> Related: [install.md](install.md) (log paths), [writing_apps.md](writing_apps.md) (app CFLAGS), [`todo/journal.md`](todo/journal.md) (**planned** session journal — not this)  
> Tools: `tools/logs.sh` — tail or clear files only

## What these are

**Debug logs** are freeform, compile-time-controlled text lines from `log_error` / `log_warn` / `log_info` / `log_debug` / `log_trace` (and optional IPC/OPS/DB channels). They answer:

> *What is this process doing right now?*

They are **not** a session recording. They do not use JSONL, do not have a stable event schema for playback, and are not switched on per user session at runtime.

They **are** what Facade uses today for ops and troubleshooting: spawn, HELLO, TAKE/RELEASE, SIGNAL_IN, reload, and so on.

---

## Line format

Always (see `facade/src/log.h`):

```text
2026-12-13T16:39:01.123 INF [pid] file:line: msg
2026-12-13T16:39:01.123 INF [pid s2] file:line: msg   (after facade_log_set_session)
```

| Piece | Meaning |
|-------|---------|
| Timestamp | Wall-clock **local** time, millisecond precision — order events across per-process files |
| Level tag | `ERR` / `WRN` / `INF` / `DBG` / `TRC` (+ optional `IPC` / `OPS` / `DB`) |
| `[pid]` | Process id (distinguishes restarts when a file is appended) |
| `[pid sN]` | Session id when set |
| `file:line` | Source location |

There is **no** `seq`, **no** `role` (app/face/broker), **no** typed payload envelope. Correlating a full UI session means reading **several** text files and guessing alignment from timestamps.

---

## Levels and channels (compile-time)

Defined in `facade/src/log.h` unless overridden with `-D`:

| Macro | Values | Default |
|-------|--------|---------|
| `FACADE_LOG_LEVEL` | **0** off · **1** error · **2** warn · **3** info · **4** debug · **5** trace | **4 (debug)** |
| `FACADE_LOG_FILE` | define → **file only** (no stderr); undef → stderr | unset → stderr (unless Makefile sets it) |
| `FACADE_LOG_IPC` | `1` = every send/recv/drain | `0` (many core Makefiles force `1`) |
| `FACADE_LOG_OPS` | `1` = opcode emit/parse | `0` (face/broker often force `1`) |
| `FACADE_LOG_DB` | `1` = DB queries | `0` (broker often forces `1`) |
| `FACADE_LOG_TIME` | `1` = µs timestamps (extra) | `0` |
| `FACADE_LOG_COLOR` | `1` = ANSI on stderr | `1` |
| `FACADE_LOG_TESTING` | tests: `log_init(NULL)` → test tmp log | off |

Level macros for code:

| Level | Macro | Tag |
|-------|-------|-----|
| 1 | `log_error(...)` | ERR |
| 2 | `log_warn(...)` | WRN |
| 3 | `log_info(...)` | INF |
| 4 | `log_debug(...)` | DBG |
| 5 | `log_trace(...)` | TRC |

**There is no debug vs release build profile.** Root and component Makefiles use a single flavor, essentially always `-O2`, with logging left at the header default or forced on via `-DFACADE_LOG_*`. `config.mk` does not set log flags.

---

## How to turn logging on / off

### Reality: rebuild, not a runtime switch

| Wanted | How |
|--------|-----|
| Quieter / “production” | Rebuild that binary with e.g. `-DFACADE_LOG_LEVEL=1` (or `0` for off) |
| More verbose | `-DFACADE_LOG_LEVEL=5` and optionally `-DFACADE_LOG_IPC=1` |
| File vs stderr | Define or undefine `FACADE_LOG_FILE` at compile time |
| Stop writing files | Rebuild quieter **or** delete files (`tools/logs.sh --clear`); no live mute |
| View / clear files | `tools/logs.sh` — **does not change level** |

Example (one directory):

```bash
make clean
make CFLAGS="-std=c99 -Wall -Wextra -pedantic -O2 -DFACADE_LOG_LEVEL=1 -DFACADE_LOG_FILE"
```

Preserve other flags your Makefile already needs (`-fPIC`, `-I…`, etc.) — a bare `CFLAGS=…` **replaces** `?=` defaults for that invocation; some Makefiles still `+=` IPC/FILE after include.

### What does **not** exist today

- No `log_level` in `~/.facade/config`
- No `FACADE_LOG_LEVEL=…` environment variable read at runtime
- No SIGHUP / admin / acme command to change level on a running process
- No `make debug` / `make release` targets

### Default in the tree (practical)

Many production-bound Makefiles already force file logging and chatty channels, e.g.:

| Target | Typical forced flags |
|--------|----------------------|
| `facade/src/com` | `-DFACADE_LOG_IPC=1 -DFACADE_LOG_FILE` |
| `facade/src/bind` | same |
| `facade/src/face` | `-DFACADE_LOG_IPC=1 -DFACADE_LOG_OPS=1 -DFACADE_LOG_FILE` |
| `facade/src/broker` | `-DFACADE_LOG_IPC=1 -DFACADE_LOG_OPS=1 -DFACADE_LOG_DB=1 -DFACADE_LOG_FILE` |
| apps (`hello`, `countdown`, `facade-acme`, …) | `-DFACADE_LOG_FILE` (level still default **4**) |
| tests | `-DFACADE_LOG_FILE -DFACADE_LOG_TESTING` |

So an installed tree is effectively **always in debug logging** until you override CFLAGS yourself.

---

## Where logs go

With `FACADE_LOG_FILE` (file only, no stderr):

| Component | Location |
|-----------|----------|
| facaded | `$FACADE_HOME/log/facaded.log` (default `~/.facade/log/facaded.log`) |
| groucho and many apps | `$FACADE_HOME/log/{app-name}.log` |
| veneer | **Hardcoded** `/home/clam/dev/tmp/veneer-%u.log` in source (developer-specific; see logging.md migration) |
| dandy | often stderr / face log path |
| tests | under test tree tmp when `FACADE_LOG_TESTING` |

Without `FACADE_LOG_FILE`: **stderr** (handy for test binaries and squiz one-shots).

Helpers:

```bash
tools/logs.sh              # last 20 lines of each $FACADE_HOME/log/*.log
tools/logs.sh facaded      # tail -f facaded
tools/logs.sh --clear      # delete $FACADE_HOME/log/*.log and common face logs
```

`update.sh` / `clean.sh` may clear logs depending on flags — see `tools/about.md`.

### Never unlink open log files

A process holding a log fd follows the inode, not the path. Deleting the file
while it's open sends the inode to Trash (or orphans it) — the process keeps
writing to an invisible file and new logs never appear. Truncate instead:
`> file`. Always clear logs *before* test runs, never during.

### Caveat: bind library often missing from app logs

`libfacade-bind` links `log.o` from `libipc.a` with `--exclude-libs,libipc.a`, so `facade_log_fp` can be **library-private**. The app’s `log_init()` opens the **executable’s** log, not necessarily the .so’s.

**Symptom:** zero `bind:` / `SIGNAL_IN` lines in `countdown.log` even when reconnect/replay ran.

**Workarounds:** face / facaded logs; temporary `fprintf`; rebuild bind without isolation for a local experiment (do not ship that). This is a known footgun, not a second logging system.

---

## What debug logs are good for

- “Did facaded SPAWN the face?” / “Why TAKE busy?”  
- Live `tail -f` while developing  
- Post-mortem of a crash or stuck replace  
- Correlating broker lifecycle with face/app activity via timestamps  

## What they are not good for

- Greppable **one-file** session story for an agent  
- **Playback** (re-drive app or face)  
- Stable machine schema (advisors, tests asserting event sequences)  
- Per-session opt-in recording with `0600` privacy defaults  
- Runtime on/off for end users  

---

## Debug logs vs journal (planned)

Session journaling is **separate** and **not implemented**. Design: [`todo/journal.md`](todo/journal.md); demo hook: [`../PLAN.md`](../PLAN.md) Phase 4.

| | **Debug logs (this doc)** | **Journal (planned)** |
|--|---------------------------|------------------------|
| Purpose | Developer/ops: what is the process doing? | Session record: debug/playback/advisor evidence |
| Form | printf-style text | JSONL, one event per line |
| Schema | Informal; freeform messages | Versioned envelope (`v`, `seq`, `t`, `role`, `ev`, …) |
| Order | Timestamps only | Monotonic **`seq`** per file |
| On/off | **Compile-time** level / channels | **Runtime opt-in**: `FACADE_JOURNAL`, acme `{"cmd":"record"}` |
| Default | Usually **on** (level 4) | **Off**; no file until enabled |
| Scope | Per process; many files across seats | Per process (v0: `libfacade-bind` only) |
| Path | `$FACADE_HOME/log/*.log`, face tmp paths | `$FACADE_HOME/journal/<app>-<pid>.jsonl`, mode `0600` |
| Payloads | Mixed into prose; not a contract | Typed `var`/`sig` fields for replay (app-local) |
| Broker | Lifecycle lines in `facaded.log` | v0: **no** broker journal; later **meta only**, no var payloads |
| Audience | Human reading logs | Human, LLM (`grep '"ev":"ready"'`), playback/advisor readers |
| Tooling | `tools/logs.sh` | Planned readers; not `logs.sh` |

**Rule of thumb:**

- Fix the **daemon** → read **debug logs**.  
- Explain or replay a **UI session** → use the **journal** (once it exists).  

They can coexist: debug logs stay for development; journal is an opt-in artifact for demos, tests, and advisors. Journal must **not** mirror var payloads into `facade_log` / broker logs by default.

---

## Related code and docs

| Path | Role |
|------|------|
| `facade/src/log.h` | Levels, macros, line format |
| `facade/src/com/log.c` | Implementation (`facade_log_open`, etc.) |
| `facade/src/log-plan.md` | Historical logging notes |
| Component Makefiles | Forced `-DFACADE_LOG_*` |
| `tools/logs.sh` | Tail / clear |
| `facade/doc/writing_apps.md` | App author logging CFLAGS |
| `facade/doc/todo/journal.md` | Future session journal (not this) |

## Non-goals (this document)

- Changing default log levels or adding a release profile (separate work)  
- Replacing journald/stderr capture for systemd services  
- Implementing the journal (see `todo/journal.md`)  
