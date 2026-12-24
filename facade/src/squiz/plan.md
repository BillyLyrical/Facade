# facade/src/squiz — one-shot facade runtime

CLI + file policy shell over `libfacade-broker`. No config, no DB, no
daemon: face + blueprint + logic in, window out. Preview mode
(no `-l`) uses `libfacade-bind` as an in-process app so REGISTER → face
handoff still runs through the mechanism.

## Files

| Path | Role |
|------|------|
| `squiz.c` | CLI, file-based i18n, spawn policy, socket-path resolution |
| `Makefile` | links broker + bind + parse objs; rpath `~/.facade/lib` then in-tree |

## Lint / stats

- `--lint` — parse/validate/lint only; exit 1 if any WARN.
- `--stats` — density report (`stats: widgets=…` + `busiest: …`); works
  alone with `-b` or combined with `--lint`. Never gates exit by itself.
- Dense blueprints are fine (no L2 many-children rule).

## Socket paths (why a flat pair, not a tmpdir)

Two sockets per run: `…-face.sock` (faces dial) and `…-bind.sock` (apps
dial). Resolution order:

1. `-d ARG` — highest. `ARG` is a directory (pair lands inside) or a
   template containing `XXXXXX` (`PATH-XXXXXX.sock` → `PATH-<id>-face.sock`
   + `PATH-<id>-bind.sock`).
2. `$FACADE_HOME/sock/` (or `~/.facade/sock/`) **if the home dir exists**.
3. `$TMPDIR`
4. `/tmp/`

`face-uri` / `bind-uri` are logged on every run so an `ssh -L` wrapper
never has to scrape a hidden tmpdir.

- **Flat, not nested:** `sock/` is the established home (`facaded.sock`,
  `face.sock`). A `mkdtemp` subdir would be the odd shape.
- **Unique stem anyway:** two live squizs must coexist (demo Phase A runs
  narrator + countdown). A fixed name collides; `/tmp` UDS squatting is real.
- **No `mkdtemp`/`mkstemp`:** those insist `XXXXXX` sit at the end of the
  template, and our names carry `-face`/`-bind` + `.sock`. We expand the
  X's ourselves (pure string op; nng `bind()`s the files).
- **Cleanup is `unlink`×2** — never `system("rm -rf")`, never `rmdir` of a
  shared dir.

## Rules

- Mechanism (parse/emit, surface SM, wire) stays in `libfacade-broker`.
  squiz owns CLI + file policy only.
- posix_spawn needs absolute paths; blueprint path must be absolute.
- `--` separates squiz flags from logic argv.

## Logging (logging.md §squiz)

squiz is a CLI tool: its own lines go to stderr via `log_init("/dev/stderr")`.
It never writes `$FACADE_HOME/log/`. It works with no facaded and no
`broker.db` — it is the config+sink host for the processes it spawns.

The leaf is hijacked through env, not through a second logging mode.
Before every `posix_spawn`, squiz exports:

- `FACADE_LOG_PATH` = `stdout`|`stderr` (default stderr; `--log-stdout`
  flips it). `log_init(NULL)` in the child lands on that inherited stream
  instead of deriving `$FACADE_HOME/log/<name>.log`. An explicit
  `log_init(path)` still wins.
- `FACADE_LOG_LEVEL` = squiz's own level (default 2, `-v`/`--log-level N`
  override; `-v` == `--log-level 4`).

Apps/faces stay pure leaf callers — they keep `log_init(NULL)` +
`log_*()` and never `fprintf`. Bytes do not flow *through* squiz; the
child writes straight to the shared fd. Harnesses read one stream
(`squiz … 2>run.log` catches squiz and every child). Lines carry
`[pid] file:line:` so sources stay distinguishable.

Flags: `-v`, `--log-level N` (0..5), `--log-stdout`. No `--log-file` —
`FACADE_LOG_PATH=<path>` is already that.
