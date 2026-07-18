# facade-log — Logging Plan

Header-only logger (`src/log.h`). Compile-time control, zero runtime cost when disabled.

## Levels

| Level | Macro | Purpose |
|-------|-------|---------|
| 0 | (off) | All logging disabled |
| 1 | `log_error()` | Fatal errors, allocation failures |
| 2 | `log_warn()` | Recoverable issues, retries |
| 3 | `log_info()` | Server start, client connect |
| 4 | `log_debug()` | Parse errors, validation failures |
| 5 | `log_trace()` | Entry/exit, packet dumps |

## Configuration

```c
#define FACADE_LOG_LEVEL 4   /* 0=off, 1=error, 2=warn, 3=info, 4=debug, 5=trace */
#define FACADE_LOG_COLOR 0   /* ANSI colors: 1=on, 0=off */
#define FACADE_LOG_FILE  "facade.log"  /* optional file output */
```

Set via compiler flags: `-DFACADE_LOG_LEVEL=1` for production.

## Output Format

```
[INF] file.c:42: message here
```

Color mode adds ANSI codes: red=error, yellow=warn, cyan=info, green=debug, gray=trace.

## Debug Helpers

```c
DBG_ENTER("func_name")   /* trace entry */
DBG_LEAVE("func_name")   /* trace exit */
DBG_DUMP(ptr, count)     /* hex dump bytes */
```

No-op below level 4.

## Integration

```c
#include "../log.h"   /* from src/parse/ or src/com/ */

log_info("server listening on %s", url);
log_error("nng_dial failed: %s", nng_strerror(rv));
log_debug("property %d not allowed on widget %d", prop, widget);
```

## File Logging

Define `FACADE_LOG_FILE` to enable. Call `facade_log_open("path")` at startup, `facade_log_close()` at shutdown. Writes to both stderr and file.

## Usage by Module

| Module | log_error | log_warn | log_info | log_debug | log_trace |
|--------|-----------|----------|----------|-----------|-----------|
| parser.c | alloc fail | — | — | syntax errors | — |
| validate.c | — | — | — | schema violations | — |
| emitter.c | — | — | — | — | — |
| translate.c | — | — | — | — | — |
| ipc_server.c | nng failures | — | server start | connect/disconnect | — |
| ipc_client.c | nng failures | — | connected | — | — |


## Future

Logging in the Future might be done over IPC to a log server.


