# log/ — the one log leaf

`libfacade-log.so` — the only log implementation in Facade. Policy lives in
[`facade/doc/logging.md`](../../doc/logging.md); this directory is just the
mechanism.

## Why a shared library

`log.o` used to live in `libipc.a`, which every `.so` embeds under
`-Wl,--exclude-libs`. That gave `libfacade-bind`, `libfacade-face`, and
`libfacade-broker` each a **private** `facade_log_fp` — and the bind library's
lines silently vanished from the app's file. The broker grew `log_bridge.c`
and a host-side `log_host.o` copy just to stitch two of those states together.

One shared leaf linked by the executable **and** every `.so` makes
`facade_log_fp` unique **by construction**, not by discipline. The bridges die.

## Files

| File | Purpose |
|------|---------|
| `log.c` | The whole leaf: open/close, runtime level, write, rollover |
| `Makefile` | Builds `libfacade-log.so.$(FACADE_SDK_YEAR)` into `facade/lib/` |
| `../log.h` | The only public surface (macros + `facade_log_*`) — kept at `facade/src/log.h` so every `#include "../log.h"` still works |

## Invariants

- **Fail-dead.** No alloc, no locks, no recursion on the write path.
  `fopen` fails → one stderr notice, then a null sink. A write fails →
  circuit breaker (close, stop). Never abort. A broken log costs one failed
  write; the process stays alive.
- **Runtime level only.** Default 2 (warn) — quiet demo with zero config.
  `FACADE_LOG_TESTING` builds default to 4. facaded pushes the value; there
  is no compile-time level knob and no `LOG_LEVEL` Makefile option.
- **Channels are debug-grade.** `log_ipc` / `log_ops` / `log_db` emit only at
  level ≥ 4; their tag stays in the line for grep. No `-DFACADE_LOG_IPC=1`.
- **`log_init(NULL)` derives the path**: `$FACADE_HOME/log/<argv0>.log`.
  Binaries pass NULL. CLI tools never call `log_init` and stay on stderr.
  No hardcoded developer paths anywhere.
- **Growth is opt-in.** Default off (append forever). Daily rename +
  retention is lazy on write — no cron, no rotation daemon.

## Consumers

Every exe and every `.so` links `-lfacade-log` (via `facade-bind.pc` /
`facade-face.pc` for apps and faces). `libipc.a` no longer contains `log.o`.
