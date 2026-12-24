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
caps, events store, journal, squiz log routing — squiz stays broker- and
DB-independent (parked).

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

## Open discussion — squiz (parked, undecided)

> Conversation 2026-12-24, parked mid-thread. **Nothing below is policy yet** —
> recorded so we can pick it up when squiz itself is next touched.

The thread:

- **squiz must work where and when facaded isn't running**, and must not talk
  to or need facaded at all. It is a linter/preview harness, not a session
  participant.
- Therefore **it must not need `broker.db` either**: if applying the level
  policy required a DB call, squiz would simply do simple logging to
  stdout/stderr instead of participating in the policy chain.
- **Harnessability is desired behaviour**: other tools should be able to run
  squiz and read its output — stdout/stderr as the contract matters (consistent
  with the CLI rule above, but stronger: it is an API, not just convention).
- In preview mode **squiz would set its apps' log levels and proxy their logs
  to its stdout/stderr** — it stands in for facaded as the config+sink host of
  the processes it spawns.
- Possibly **squiz's command line takes log options** (`--log-level`,
  `--log-file`) — direct, local control; no DB row, no push.
- One structural idea: **the logging lib grows two modes**, if it needs any at
  all for this to work —
  1. talk to facaded for config, write to `$FACADE_HOME/log/*.log` (the policy
     above), or
  2. talk to the host (squiz) for config and feed lines to that host instead
     of to disk.
  An alternative with no mode split: squiz spawns with env overrides
  (level + sink/path) and the leaf stays single-mode, ignorant of who asked.

Unresolved: whether `libfacade-log` grows a config/sink indirection for
hosts like squiz, or squiz stays entirely outside the policy (env or CLI
defaults, stdout/stderr only, no `$FACADE_HOME/log/squiz/` namespace). Parked
until squiz is picked up.
Every app links to `libfacade-log` (correct??) so it would be useful for Squiz
to use the `libfacade-log`pathway as well.  

