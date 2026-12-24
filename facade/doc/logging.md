# logging — one way to record

> Status: **policy — rewritten 2026-12-24** (debug stream only; broker events and
> session journal are explicitly **out of scope** — see Non-goals)
> Related: [debug_logs.md](debug_logs.md) (how-to — trim to match when this lands),
> [install.md](install.md) (paths), `tools/logs.sh`
> Scope: what each process records, where it lands, who controls verbosity, and what may never log.

## Principle

**Each process records what it owns. Stories come from the owner of the knowledge.**

- Faces own *rendering* — they know "widget X got text Y". Nothing operational.
- The broker owns *topology* — who connected, what spawned, what swapped, what policy changed.
- Apps own *domain* — what was asked, what values moved, what a session did.

**One artifact: the debug stream** — freeform text lines, one file per process.

| Artifact | Owner | Answers | Form | Where |
|---|---|---|---|---|
| **debug** | every process | what is this code doing right now | freeform text lines | `$FACADE_HOME/log/<name>.log` (CLI tools: stderr) |

Unification is a **reader** concern (`tools/logs.sh`, grep), never a storage concern.

## 1. Debug — freeform text, one file per process

**Path rule: `$FACADE_HOME/log/<name>.log`. That is the whole rule.**

- Keyed by **process name** (`facaded`, `countdown`, `veneer`, …). Never per
  library/component (no `libipc.log`), never per widget, never per session.
- **Apps and faces write files. Never stderr.** A face's log is user-facing:
  `$FACADE_HOME/log/veneer.log` — same rule as apps.
- **CLI tools** (`facade-ctl`, `facade-identity`, squiz, …) log to **stderr**.
  They are pipes, not daemons; their output is a contract, not an artifact.
- **`facaded` keeps `$FACADE_HOME/log/facaded.log`** like any app. It also owns
  the *level policy* (below) — but it **never carries other processes' log lines**.
  Policy travels through facaded; lines go straight from writer to disk.
- **Path policy lives only in `log_init(NULL)`**: derive `FACADE_HOME` (fallback
  `~/.facade`) + `argv[0]` basename → append `$FACADE_HOME/log/<name>.log`.
  Binaries pass `NULL`; the per-binary `snprintf` path blocks die.
  **No hardcoded developer paths anywhere** — a path that only works on one
  machine is a bug (the faces' `/home/clam/dev/tmp/…` included).
- **One log state per process.** The executable and every `.so` it links write
  through **one `libfacade-log.so`** — a single shared leaf everyone links.
  This is the fix for the known `libfacade-bind` footgun (`log.o` pulled from
  `libipc.a` under `--exclude-libs` → library-private state → `bind:` lines
  silently vanish). One `facade_log_fp` per process **by construction**, not by
  discipline.
- **Format unchanged**: `TS LEVEL [pid sN] file:line: msg`. Multiple instances
  of one process name append to the one file; `pid` + `sN` distinguish — that is
  why they are in the line.
- **Fail-dead.** Logging must never take a process down or stall it:
  - the write path allocates nothing, takes no locks, never recurses;
  - `fopen` fails → one notice on stderr, then a null sink (silent drop is a
    known bug — fixed);
  - a write fails mid-run (disk full, EIO) → circuit breaker: close, stop
    writing, **never abort**;
  - a broken log costs one failed write. The process keeps running — deaf, not
    dead.

### Level — runtime, DB-controlled, facaded-owned

- **The level lives in `broker.db`**: a policy table `target → level`.
  Authority chain is **DB only** — no config-file key, no Makefile knob.
- **The schema carries the `target` column from day one** (`global`, later
  `app:<name>`, `face:<name>`, host when needed). **v1 only writes the `global`
  row**; when overrides arrive, most-specific wins.
- **Built-in default: `2` (warn).** The demo is quiet with zero configuration —
  this is the don't-spam-the-user guarantee.
- **facaded owns it**: materializes the default row at startup, applies admin
  changes (the policy admin — groucho — goes through facaded), and
  **live-pushes** the value — apps on HELLO, faces at spawn. DB is truth; push
  is the live channel. A process that never attach simply runs at the built-in
  default.
- **One runtime gate** in `facade_log_write`. Builds compile everything in — a
  raised admin level must always work. The `LOG_LEVEL` Makefile option and
  per-binary `FACADE_LOG_LEVEL` games die.
- **Channels are debug-grade.** `log_ipc` / `log_ops` / `log_db` are gated by
  runtime level ≥ 4 like any debug line; their level tag (`IPC`/`OPS`/`DB`)
  stays in the line for grep. The `-DFACADE_LOG_IPC=1`-style forces in the
  com/bind/face/broker Makefiles die.
- **Tests**: `FACADE_LOG_TESTING` builds fall back to **4**, so unit-test
  breadcrumbs work with no DB and no broker.
- **No SIGHUP, no signal relevel** — facaded push is the mechanism.

### Growth — a policy decision, stored next to the level

- **Default: off.** Append forever; `tools/logs.sh --clear` between test runs.
  Quiet-by-default (level 2) keeps this safe for the demo.
- **Opt-in rollover** lives in the same policy table — an admin decision, not
  hardcoded behavior. v1 ships a couple of options; more may come later (size
  caps, …).
- The daily option renames on the first write after midnight:
  `<name>.log` → **`<name>.log.YYYY-MM-DD`** (sorts year-month-day) plus a
  retention field. Lazy — executed on write. No cron, no rotation daemon.

## Ownership at a glance

| Who | debug stream | level source |
|---|---|---|
| face (veneer/flintlock/…) | `$FACADE_HOME/log/<face>.log` | pushed at spawn |
| app (countdown, acme, …) | `$FACADE_HOME/log/<app>.log` | pushed on HELLO |
| broker (facaded) | `$FACADE_HOME/log/facaded.log` | reads/writes DB; **only writer of policy** |
| CLI tools (facade-ctl, squiz, …) | stderr only | built-in default (no broker) |
| tests | `test/<name>/log/` | `FACADE_LOG_TESTING` → 4 |

## Migration — v1 scope

Priority order. Verified against the tree 2026-12-24. The bar: *not exhaustive —
just never spam the demo user.*

- [x] **`libfacade-log.so` leaf** — one shared log implementation for the
      executable and every `.so`; retire the `--exclude-libs` split in
      `bind/Makefile` and the `-lipc`-for-log hack in `facade-bind.pc`.
- [x] **`log_init(NULL)` derives the path**; kill the per-binary `snprintf`
      blocks.
- [x] **Faces → `$FACADE_HOME/log/<face>.log`**; delete every hardcoded
      developer path — veneer/trinket/dandy/pewter/flintlock sources,
      `tools/logs.sh`, `tools/update.sh`/`clean.sh`, tests that grep
      `~/dev/tmp`, doc references.
- [x] **Runtime level** — `broker.db` policy table (`target → level`, global
      row default 2); facaded materializes, owns, and live-pushes (HELLO +
      spawn); runtime gate in `facade_log_write`.
- [x] **Channels under the gate** — remove `-DFACADE_LOG_IPC/OPS/DB=1` from the
      com/bind/face/broker Makefiles; drop any `LOG_LEVEL` Makefile option.
- [x] **Fail-dead leaf** — stderr notice + null sink on open failure; circuit
      breaker on write failure.
- [x] **Opt-in rollover** — default off; daily dated rename + retention as the
      v1 options.
- [x] **`tools/logs.sh` rewritten to this policy** — operate only under
      `$FACADE_HOME/log/`; drop `~/dev/tmp` hacks; view/clear current and
      dated files.
- [x] **`debug_logs.md` trimmed** to the how-to; points here for policy.
- [x] **Test log homes** — unit tests keep the relative `log/` (== `test/<name>/log/`);
      integration tests read app/face logs from `$FACADE_HOME/log/` under their
      own test home; no test reads `~/dev/tmp`. AGENTS.md's
      "clear `~/.facade/log/` before every test" line is gone — tests
      never touch the demo home's log dir.)

**Deferred** (not v1): policy-admin UI for overrides (v1 = the table + an
admin/ctl path), per-app/face rows honored at runtime, host granularity, size
caps, events store, journal. squiz log routing is **not** deferred — see
§squiz below (env sink override, done 2026-12-25).

## Non-goals

- SQL for debug lines, or a second log store.
- Per-level files (`countdown.error.log`) — level is a field in the line; an
  errors-only view is `grep`, a reader concern.
- Log lines flowing through facaded — it carries policy, never lines.
- Signal-based relevel (SIGHUP) — facaded push is the mechanism.
- A rotation engine or cron — growth policy is DB-controlled and executed
  lazily on write.
- Pixel/session recording — that is journal replay territory, not logging.

---

## squiz (resolved 2026-12-25)

The 2026-12-24 thread is settled: **the leaf grows a tiny env sink override;
squiz stays a CLI tool outside the policy chain.** No IPC, no FIFO, no
second logging mode, no `$FACADE_HOME/log/squiz/` namespace.

### Contract

- **squiz is a CLI tool** — its own lines go to stderr (the rule above).
  It never writes `$FACADE_HOME/log/`.
- **It must work with no facaded and no `broker.db`.** It is the
  config+sink host for the processes it spawns, not a session participant.
- **Harnessability is an API:** other tools run squiz and read its
  stdout/stderr. Child lines land on an inherited stream, so
  `squiz … 2>run.log` captures squiz *and* every child in one file.
- **Apps/faces stay pure leaf callers.** They keep calling
  `log_init(NULL)` / `log_warn(...)` — never `fprintf`. The hijack is a
  destination change inside `libfacade-log`, not an app-side special case.

### Mechanism (env overrides, leaf stays single-mode)

Two spawn-time env vars, same shape as facaded's existing
`FACADE_LOG_LEVEL` push. `log_init(NULL)` honors both; an explicit
`log_init(path)` always wins (that is squiz's own `log_init("/dev/stderr")`).

| Env | Values | Effect |
|-----|--------|--------|
| `FACADE_LOG_PATH` | `stdout` \| `stderr` \| a file path | sink for `log_init(NULL)`. Stream values borrow stdio (never `fclose`d, no rollover). Any other value is a file path (falls back to the derive rule only when unset). |
| `FACADE_LOG_LEVEL` | `0`..`5` | level, as before. |

squiz exports both before every `posix_spawn`:

```
squiz --log-level N [--log-stdout]
  setenv FACADE_LOG_PATH = stdout|stderr   (default stderr)
  setenv FACADE_LOG_LEVEL = N              (default 2; -v == --log-level 4)
  └─ child: log_init(NULL) → facade_log_write → inherited fd 1 or 2
```

What this is **not:** bytes flowing *through* squiz. There is no reader
loop, no partial-line buffering, no interleaving hazard with squiz's own
logs. squiz configures the destination; the leaf writes straight to the
shared fd. Lines already carry `[pid] file:line:`, so a harness can tell
sources apart. Move to a real relay only if squiz ever needs to rewrite
lines in flight (it does not today).

### squiz flags

| Flag | Meaning |
|------|---------|
| `-v` | same as `--log-level 4` |
| `--log-level N` | `0`off `1`err `2`warn `3`info `4`debug `5`trace. Applies to squiz and to spawned children. Explicit `--log-level` beats `-v`. |
| `--log-stdout` | children log to stdout (default stderr). squiz's own lines stay on stderr either way. |

`--log-file` is unnecessary: `FACADE_LOG_PATH=<path>` already covers it
(children append the same file via `O_APPEND`). Expose a flag only if a
caller asks.

### Why not the alternatives

- **Two logging modes / host IPC in the leaf** — the parked idea (2).
  Rejected: squiz must not need facaded, and a relay adds deadlock and
  buffering failure modes for zero current gain.
- **squiz outside `libfacade-log` entirely** — apps would `fprintf` or
  skip `log_init`. Rejected: apps already link the leaf; one path for
  every emitter is the whole point of the shared library.


