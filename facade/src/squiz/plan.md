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
