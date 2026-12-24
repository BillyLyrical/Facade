# logging — one way to record

> Status: **policy sketch** (this doc is the SoT for the policy; open points flagged)  
> Related: [debug_logs.md](debug_logs.md) (current regime / debug how-to — trim to match when this lands), [todo/journal.md](todo/journal.md) (journal event schema), [install.md](install.md) (paths), `tools/logs.sh`  
> Scope: what each layer records, where it lands, and what may never log.

## Principle

**Each layer records what it owns. Stories come from the owner of the knowledge.**

- Faces own *rendering* — they know "widget X got text Y". Nothing operational.
- The broker owns *topology* — who connected, what spawned, what swapped, what policy changed.
- Apps own *domain* — what was asked, what values moved, what a session did.

Three artifacts follow. Never mix them.

| Artifact | Owner | Answers | Form | Where |
|---|---|---|---|---|
| **debug** | app + broker processes | what is this code doing right now | freeform text lines | `$FACADE_HOME/log/<app>.log` |
| **events** | broker | what happened to the topology (audit) | SQL, one table | `$FACADE_HOME/db/events.db` |
| **journal** | app | what this session did (playback/LLM) | JSONL, opt-in | `$FACADE_HOME/apps/<identity>/journal.jsonl` |

Unification is a **reader** concern (`tools/logs.sh`, jq, sqlite3), never a storage
concern. No artifact is written to SQLite except events.

---

## 1. Debug — freeform text, one file per app

**Path rule: `$FACADE_HOME/log/<app>.log`. That is the whole rule.**

- Keyed by **app** (the running process: `facaded`, `facade-acme`, `countdown`, …).
  Never per library/component (no `libipc.log`), never per widget, never per face.
- **Faces write no log files.** Face logging is debug-only and goes to **stderr**:
  run one by hand → your terminal; spawned by facaded → inherited stderr (systemd
  or the test harness captures it). The only story a face can tell is already
  told by the broker (spawn/crash) and its own pixels.
- **CLI tools** (`facade-ctl`, `facade-identity`, …) log to **stderr**. They are
  pipes, not daemons.
- **`facaded` keeps `$FACADE_HOME/log/facaded.log`** for its debug stream —
  same rule as apps. Its *story* is events (§2), not this file. *(Open point:
  demote facaded debug to stderr too, leaving SQL events as its only record.)*
- **One log state per process.** The executable and every `.so` it links write to
  the same sink through one `facade_log_fp`. Today `libfacade-bind` gets a
  library-private copy (`log.o` linked from `libipc.a` with `--exclude-libs`),
  so `bind:` lines silently vanish from the app's file — a known footgun
  (see debug_logs.md "Caveat"). Fix before any of this is true: logging becomes
  one leaf everyone links (e.g. `libfacade-log.so`), not one `log.o` per archive.
- **Path policy lives only in `log_init(NULL)`**: derive `FACADE_HOME` (fallback
  `~/.facade`) + `argv[0]` basename → open `$FACADE_HOME/log/<app>.log` for
  append. Binaries pass `NULL` and stop `snprintf`-ing paths (veneer's hardcoded
  `/home/clam/dev/tmp/…` dies here).
- **Format unchanged**: `TS LEVEL [pid sN] file:line: msg`. Multiple instances of
  one app append to the one file; `pid` + `sN` distinguish — that is why they are
  in the line.
- **Level**: compile ceiling (`FACADE_LOG_LEVEL` macro), runtime floor via
  `FACADE_LOG_LEVEL` **env read at `log_init`** (does not exist today). Default
  **3 (info)**; tests and gates export `4` when they assert on debug lines.
  *(Open point: if default 3 breaks a beloved grep, flip to 4 and quiet installs
  via env.)* No live relevel (no SIGHUP/admin level command).
- **Rotation: none.** Append forever; `tools/logs.sh --clear` between test runs
  (AGENTS.md already prescribes this). Size caps are a non-goal.

## 2. Events — broker, SQL

The authoritative *"what happened to my windows"* record and the audit trail
(dexterity's future "audit log" is this table, not a second system).

**One main table, one file: `$FACADE_HOME/db/events.db`** — separate from the
faces registry DB so reseeding the registry never eats history. The broker
creates it at startup (`IF NOT EXISTS`) and only appends.

```sql
CREATE TABLE IF NOT EXISTS events (
  seq     INTEGER PRIMARY KEY AUTOINCREMENT,
  ts      REAL    NOT NULL,             -- unix seconds, wall clock
  kind    TEXT    NOT NULL,             -- see kinds
  session INTEGER, surface INTEGER, handle INTEGER,
  who     TEXT,                         -- app_name / face id / admin name
  detail  TEXT                          -- JSON extras: reason, face_type, error, key=value
);
```

**Kinds** (the topology vocabulary — extend sparingly):

| Area | kinds |
|---|---|
| connect | `hello` (admin granted/demoted), `disconnect` |
| surface | `surface_open`, `surface_close` (reason) |
| faces | `face_spawn`, `face_ready`, `face_crash`, `face_swap` (reason), `take`, `release` |
| app | `load`, `reload`, `surface_ready` (reason) |
| policy | `admin_change`, `share_change`, `prefs_change` |
| peer | `peer_up`, `peer_down`, `peer_hello` |

- **Always on, low volume** (a demo session is dozens of rows). Not debug: no
  IPC chatter, no per-var noise.
- Reads: `sqlite3 $FACADE_HOME/db/events.db` or `tools/logs.sh events` (a thin
  query wrapper). No app or face ever writes here — only the broker.
- Events record **topology**. What the values *were* is the journal's job.

## 3. Journal — app, JSONL (opt-in)

Per [todo/journal.md](todo/journal.md): a deliberate, replayable record of one UI
session — signals in, vars out, load/reload, ready — with `seq`, for debug,
playback, advisors, and LLM evidence. `record` **off by default**; `0600` when on.

**Location: the app's own dir** — `$FACADE_HOME/apps/<identity>/journal.jsonl`.
The app identity dir already holds the app's blueprints; the journal is the
app's own data, not ops data.

- **Rotation**: on a size cap, `journal.jsonl` → `journal.jsonl.1` → `.2` …
  (the classic `log.1` shape; keeps "current journal" a fixed path).
  *(Open point: literally `log` / `log.1` naming instead — same policy, rename.)*
- **Not debug, not ops.** Freeform developer chatter stays in §1; topology stays
  in §2. The journal records domain events in a stable schema (schema owned by
  journal.md).
- Broker events and app journal complement, never duplicate: events say *the
  surface swapped*; journal says *the count was 87 when it did*.

---

## Ownership at a glance

| Who | debug (§1) | events (§2) | journal (§3) |
|---|---|---|---|
| face (vener/flintlock/dandy) | **stderr only, never a file** | never | never |
| app (countdown, acme, …) | `$FACADE_HOME/log/<app>.log` | never | own identity dir |
| broker (facaded) | `$FACADE_HOME/log/facaded.log` | **only writer** | never |
| CLI tools (facade-ctl, …) | stderr only | never | never |

## Migration from today's regime

- [ ] Faces stop writing log files — kill `~/dev/tmp/veneer-%u.log` (hardcoded),
      `$HOME/dev/tmp/flintlock-%u.log`, dandy's ad-hoc path → stderr.
- [ ] One log state per process (fix `log.o` / `--exclude-libs` split).
- [ ] `log_init(NULL)` derives the path; kill per-binary `snprintf` blocks.
- [ ] Broker: `events.db` + one table + emit points at the kinds above.
- [ ] `FACADE_LOG_LEVEL` env read at init; default 3 (info).
- [ ] `tools/logs.sh` rewritten to the policy (drop `~/dev/tmp` hacks; add
      `events` query mode).
- [ ] `debug_logs.md` trimmed to the debug-stream how-to; points here for policy.

## Non-goals

- SQL for debug lines, or a second events store.
- A log-rotation engine (append + explicit clear).
- Live relevel (SIGHUP/admin level commands).
- Pixel/session recording — that is journal replay territory, not logging.
