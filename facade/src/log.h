#ifndef FACADE_LOG_H
#define FACADE_LOG_H

#include <stdio.h>
#include <stdint.h>

/*
 * One log state per process — facade/src/log/ (libfacade-log.so).
 * Policy: facade/doc/logging.md. This header is the only surface.
 *
 * Path rule: $FACADE_HOME/log/<name>.log. log_init(NULL) derives it
 * (FACADE_HOME, fallback ~/.facade, plus argv[0] basename). Binaries pass
 * NULL. CLI tools never call log_init and get stderr. No hardcoded paths.
 *
 * Host sink override: FACADE_LOG_PATH=stdout|stderr (or a file path) is
 * honored by log_init(NULL) only — explicit log_init(path) wins. squiz
 * exports this so its children still go through this leaf but land on
 * the inherited stream instead of $FACADE_HOME/log/ (logging.md §squiz).
 *
 * Level is runtime, DB-controlled, facaded-owned. Built-in default is
 * 2 (warn) — the demo is quiet with zero configuration. FACADE_LOG_TESTING
 * builds default to 4 so unit-test breadcrumbs work with no DB.
 *
 * Channels (log_ipc/log_ops/log_db) are debug-grade: they emit only at
 * runtime level >= 4, and their tag stays in the line for grep. There is
 * no compile-time channel switch.
 *
 * Fail-dead: the write path allocates nothing, takes no locks, never
 * recurses. fopen fail → one stderr notice + null sink. write fail →
 * circuit breaker (close, stop). Never abort.
 *
 * Line format (unchanged):
 *   2026-12-13T16:39:01.123 INF [pid] file:line: msg
 *   2026-12-13T16:39:01.123 INF [pid s2] file:line: msg   (after log_set_session)
 * Wall-clock local ms orders events across per-process files. pid
 * distinguishes restarts when a log file is appended. session is the
 * facaded session id.
 */

#define FACADE_LVL_OFF   0
#define FACADE_LVL_ERROR 1
#define FACADE_LVL_WARN  2
#define FACADE_LVL_INFO  3
#define FACADE_LVL_DEBUG 4
#define FACADE_LVL_TRACE 5

/* Channel pseudo-levels: display tag only. Gated as debug (see above). */
#define FACADE_LVL_IPC   6
#define FACADE_LVL_OPS   7
#define FACADE_LVL_DB    8

/* --- Leaf API (libfacade-log.so) --- */

void facade_log_write(int level, const char *file, int line,
                      const char *fmt, ...);

/* Prefix later lines with the facaded session id. 0 clears it.
 * Process-wide tag (C3 — concurrency.md): one process, one session
 * in the log prefix. Not seat/instance state. */
void facade_log_set_session(unsigned session_id);

/* path NULL → derive $FACADE_HOME/log/<argv0-basename>.log.
 * FACADE_LOG_TESTING → relative log/facade.log (test/<name>/log/).
 * Never called by CLI tools — they stay on stderr. */
void facade_log_open(const char *path);
void facade_log_close(void);

/* Runtime level. facaded pushes this; default 2 (warn), or 4 under
 * FACADE_LOG_TESTING. One gate lives in facade_log_write.
 * Spawn-time push for faces: facaded sets FACADE_LOG_LEVEL in the spawn
 * environment; facade_log_open picks it up if no explicit set happened. */
void facade_log_set_level(int level);
int  facade_log_get_level(void);

/* Growth policy (logging.md §Growth). Default off: append forever.
 * mode 0 = off, 1 = daily rename to <name>.log.YYYY-MM-DD.
 * retention_days 0 = keep forever. Lazy — applied on write. */
void facade_log_set_rollover(int mode, int retention_days);
void facade_log_get_rollover(int *mode, int *retention_days);

/* --- Macros --- */

#define log_init(path)  facade_log_open(path)
#define log_close()     facade_log_close()
#define log_set_session(id) facade_log_set_session(id)
#define log_set_level(n)    facade_log_set_level(n)
#define log_get_level()     facade_log_get_level()

#define log_error(...) facade_log_write(FACADE_LVL_ERROR, __FILE__, __LINE__, __VA_ARGS__)
#define log_warn(...)  facade_log_write(FACADE_LVL_WARN,  __FILE__, __LINE__, __VA_ARGS__)
#define log_info(...)  facade_log_write(FACADE_LVL_INFO,  __FILE__, __LINE__, __VA_ARGS__)
#define log_debug(...) facade_log_write(FACADE_LVL_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
#define log_trace(...) facade_log_write(FACADE_LVL_TRACE, __FILE__, __LINE__, __VA_ARGS__)

/* Debug helpers — always compiled in; the runtime gate decides. */
#define DBG_ENTER(fn)   log_trace("enter %s", fn)
#define DBG_LEAVE(fn)   log_trace("leave %s", fn)
#define DBG_DUMP(ptr,n) do { \
	for (uint32_t _i = 0; _i < (uint32_t)(n); _i++) \
		log_trace("  [%u] = 0x%02x", _i, (unsigned)((uint8_t*)(ptr))[_i]); \
} while(0)

/* Channels — debug-grade, tag in the line. No compile-time switch. */
#define log_ipc(...) facade_log_write(FACADE_LVL_IPC, __FILE__, __LINE__, __VA_ARGS__)
#define log_ops(...) facade_log_write(FACADE_LVL_OPS, __FILE__, __LINE__, __VA_ARGS__)
#define log_db(...)  facade_log_write(FACADE_LVL_DB,  __FILE__, __LINE__, __VA_ARGS__)

#endif /* FACADE_LOG_H */
