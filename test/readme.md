# test/ — Facade test tree

Two roles live here on purpose: **permanent checks** (must stay green) and
**adhoc probes** (run when you’re poking at something). Artifacts never
commit; they land under per-test `tmp/` / `log/`.

## Roles

| Role | Contract | Examples |
|------|----------|----------|
| **Permanent** | Has a `Makefile` + `test_*` / `*_test` binary **and** a line in `tools/test.sh` (or root `make test`) | `facaded_parse`, `i18n`, `lifecycle`, `com`, `contracts` |
| **Adhoc** | Manual script or one-off; no runner wiring required | `countdown/`, `groucho/` |
| **Artifacts only** | Runtime scratch from a session; no sources | `dandy_squiz/`, `facade_acme/` (only `tmp/`+`log/`) |

If a directory is permanent, **wire it into `tools/test.sh`**. An unwired
suite with a Makefile is a gap, not a feature (see [Known gaps](#known-gaps)).

## Running

```bash
tools/test.sh              # all wired permanent suites
tools/test.sh parse        # one suite (parse|i18n|store|blueprint|cache|config|golden|lifecycle|contracts|c|python|go)
make -C test/lifecycle test  # demo gate (20/20) — also wired as tools/test.sh lifecycle
make test                  # root: only test/com
```

`test.sh` builds each suite (`make -C DIR clean && make`), runs the first
`test_*` / `*_test` binary from that directory, 60s timeout, prints
PASS/FAIL/SKIP and exits non-zero on any FAIL.

## Conventions (AGENTS.md)

| What | Where |
|------|--------|
| Temp files | `test/<name>/tmp/` |
| Logs | `test/<name>/log/` |
| Shared test facade home | `test/.facade/` |
| Real facade home | `~/.facade/` (never used by tests) |
| Fixtures | `test/<name>/fixtures/` (checked in) |
| Scratch outside tests | `~/dev/Facade/tmp/` |

Root `.gitignore` already excludes `test/*/tmp/`, `test/*/log/`,
built `test_*` / `*_test` binaries, and `test/.facade/`.
Keep sources (`test_*.c`) tracked — the `!test/*/test_*.c` negation exists
for that.

Each test gets **its own** `tmp/` + `log/` so suites don’t collide when run
from `test.sh` (it `cd`s into the binary’s directory before executing).

## Layout rules

- **One directory per concern** — `NAME/` holds sources, `Makefile`,
  fixtures; never park session notes here (those go in the session
  checkpoint, not `test/task.md`-style files).
- **Binary naming** — runner picks `test_*` or `*_test`. Prefer
  `test_<thing>` for new suites.
- **Include style** — in-tree tests may use relative includes
  (`../../facade/src/bind/bind.h`). Tests that must prove the **installed
  SDK** use `#include <facade/…>` + pkg-config only (see `test/c`).
- **No `~/.facade`** — point `FACADE_HOME` at `tmp/` or `test/.facade/`.

## Inventory

### Wired permanent (`tools/test.sh`)

| Suite | What it checks |
|-------|----------------|
| `facaded_parse` | Blueprint/parse/emit/translate/macro (7 binaries) |
| `facaded_store` | SQLite store |
| `i18n` | Import, lookup, translation |
| `blueprint` | Blueprint load/apply |
| `cache` | Cache layer |
| `config` | Config parse/derive |
| `golden` | Wire-trace: HELLO→REGISTER→NEW_SURFACE→VAR_SET→CLOSE bytes match the catalog |
| **`lifecycle`** | **Demo gate: 20/20.** V4 scenarios (close, swap, app crash, face crash) |
| **`c`** | **Installed-SDK smoke** — pkg-config only; no facade-tree includes |
| `python` | Python bindings (`test_bind.py`) |
| `go` | Go bindings (`go test`) |

### Wired permanent (root `make test` only)

| Suite | What it checks |
|-------|----------------|
| `com` | IPC / nng transport (`test_ipc`) |

### Permanent-ish, **not** in `test.sh` (gaps)

| Suite | Notes |
|-------|--------|
| `facebind` | Bind ↔ face handshake + `mock_face` |
| `facade` | Blueprint + facade glue |
| `squiz` | squiz CLI |
| `quic` | QUIC transport (needs picoquic build) |
| `fonzie` | fonzie app |
| `dialog-filepicker` | Widget/dialog render (`test.sh` inside dir, not root runner) |

### Adhoc / manual

| Suite | Notes |
|-------|--------|
| `countdown/` | `test_countdown.sh` — demo repro |
| `groucho/` | `test_groucho.sh` — admin app smoke |

### Artifacts-only (no sources)

`dandy_squiz/`, `facade_acme/` — leftover `tmp/`+`log/` from sessions.
Safe to wipe; don’t treat as suites.

### Shared

| Path | Role |
|------|------|
| `test_helpers.h` | Fixture path helpers for C tests |
| `test/.facade/` | Isolated `FACADE_HOME` for harness runs |
| `test/tmp/` | Top-level scratch (`test.sh` TMPDIR) |

## Known gaps

1. **Several Makefile suites unwired** — facebind, squiz, quic, fonzie,
   facade, dialog-filepicker. Wire when green; don’t leave orphans.
2. **`blueprint` / `config` fail to build** — pre-existing: missing
   `bp_compute_identity` link; `config.h` path drift. Not introduced by
   the lifecycle/`c` wiring.
3. **`test/task.md`** — old session notes; doesn’t belong in a test tree.
4. **Built binaries sit next to sources** — gitignored, but `make clean`
   per suite (or `tools/clean.sh`) before packaging.

Note: `python` and `go` are green in `tools/test.sh` (PYTHONPATH /
`cd test/go` module root). Bare `go test ./test/go` from the repo root
still needs a workspace module — use the wired entry points.

## Adding a permanent test

1. Create `test/<name>/` with `Makefile` + `test_<name>.c`.
2. Put temps in `tmp/`, logs in `log/`, fixtures in `fixtures/`.
3. Name the binary `test_<name>` (runner glob).
4. Add `build_and_run "<name>" test/<name>` to **both** the `all` case and
   a named case in `tools/test.sh`.
5. Confirm: `tools/test.sh <name>` → PASS, and `tools/test.sh` still green.
6. Don’t commit binaries or `tmp/`/`log/` contents.

## Adding an adhoc probe

1. Script or binary under `test/<name>/`; document intent in a one-line
   header comment.
2. **Do not** add to `test.sh` until it’s deterministic and fast (<30s).
3. Clean up `tmp/`/`log/` when done, or leave them — they’re ignored.

## Design note

Physical split (`test/regression/` vs `test/adhoc/`) is deferred: the
wiring table above is the contract. Split only if adhoc keeps growing and
obscures the gate. Until then, **unwired + Makefile = gap** is the rule
that keeps the tree honest.
