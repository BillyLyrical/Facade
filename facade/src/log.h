#ifndef FACADE_LOG_H
#define FACADE_LOG_H

#include <stdio.h>

/*
 * Compile-time control:
 *   FACADE_LOG_LEVEL  0=off 1=error 2=warn 3=info 4=debug 5=trace
 *   FACADE_LOG_COLOR  1=ANSI colors (stderr only), 0=plain
 *   FACADE_LOG_FILE   define to log to file only (no stderr)
 *   FACADE_LOG_TESTING  define for tests: log_init(NULL) → tests/tmp/facade.log
 *                       facade/src tests live in facade/tests/
 *                       apps/faces/tests live in tests/ (repo root)
 *                       All test logs go to tests/tmp/
 *   FACADE_LOG_IPC    1=enable log_ipc() messages (send/recv/drain)
 *   FACADE_LOG_OPS    1=enable log_ops() messages (opcode emit/parse)
 *
 * Line format (always):
 *   2026-12-13T16:39:01.123 INF [pid] file:line: msg
 *   2026-12-13T16:39:01.123 INF [pid s2] file:line: msg   (after log_set_session)
 * Timestamp is wall-clock local time, millisecond precision — needed to
 * order events across per-process log files. pid distinguishes restarts
 * when a log file is appended. session is the facaded session id.
 */

#ifndef FACADE_LOG_LEVEL
#define FACADE_LOG_LEVEL 4
#endif

#ifndef FACADE_LOG_COLOR
#define FACADE_LOG_COLOR 1
#endif

#ifndef FACADE_LOG_IPC
#define FACADE_LOG_IPC 0
#endif

#ifndef FACADE_LOG_OPS
#define FACADE_LOG_OPS 0
#endif

#define FACADE_LVL_OFF   0
#define FACADE_LVL_ERROR 1
#define FACADE_LVL_WARN  2
#define FACADE_LVL_INFO  3
#define FACADE_LVL_DEBUG 4
#define FACADE_LVL_TRACE 5

/* --- Internal state --- */

#ifdef FACADE_LOG_FILE
extern FILE *facade_log_fp;
extern int facade_log_stderr;
#endif

/* --- Log functions (implemented in com/log.c) --- */

void facade_log_write(int level, const char *file, int line,
                      const char *fmt, ...);

/* Prefix later lines with the facaded session id. 0 clears it.
 * Process-wide tag (C3 — concurrency.md): one process, one session
 * in the log prefix. Not seat/instance state. */
void facade_log_set_session(unsigned session_id);

#ifdef FACADE_LOG_FILE
void facade_log_open(const char *path);
void facade_log_close(void);
#ifdef FACADE_LOG_TESTING
#include <sys/stat.h>
#define log_init(path) do { \
	mkdir("log", 0755); \
	facade_log_open((path) ? (path) : "log/facade.log"); \
} while(0)
#else
#define log_init(path) facade_log_open(path)
#endif
#define log_close()    facade_log_close()
#else
#define log_init(path) ((void)(path))
#define log_close()    ((void)0)
#endif

#define log_set_session(id) facade_log_set_session(id)

/* --- Public macros --- */

#if FACADE_LOG_LEVEL >= 1
#define log_error(...) facade_log_write(FACADE_LVL_ERROR, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_error(...) ((void)0)
#endif

#if FACADE_LOG_LEVEL >= 2
#define log_warn(...)  facade_log_write(FACADE_LVL_WARN,  __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_warn(...)  ((void)0)
#endif

#if FACADE_LOG_LEVEL >= 3
#define log_info(...)  facade_log_write(FACADE_LVL_INFO,  __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_info(...)  ((void)0)
#endif

#if FACADE_LOG_LEVEL >= 4
#define log_debug(...) facade_log_write(FACADE_LVL_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_debug(...) ((void)0)
#endif

#if FACADE_LOG_LEVEL >= 5
#define log_trace(...) facade_log_write(FACADE_LVL_TRACE, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_trace(...) ((void)0)
#endif

/* --- Debug helpers (no-oped when FACADE_LOG_LEVEL < 4) --- */

#if FACADE_LOG_LEVEL >= 4
#define DBG_ENTER(fn)   log_trace("enter %s", fn)
#define DBG_LEAVE(fn)   log_trace("leave %s", fn)
#define DBG_DUMP(ptr,n) do { \
	for (uint32_t _i = 0; _i < (uint32_t)(n); _i++) \
		log_trace("  [%u] = 0x%02x", _i, (unsigned)((uint8_t*)(ptr))[_i]); \
} while(0)
#else
#define DBG_ENTER(fn)   ((void)0)
#define DBG_LEAVE(fn)   ((void)0)
#define DBG_DUMP(ptr,n) ((void)0)
#endif

/* --- IPC event logging (gated by FACADE_LOG_IPC) --- */

#if FACADE_LOG_IPC
#define log_ipc(...) facade_log_write(6, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_ipc(...) ((void)0)
#endif

/* --- OPS event logging (gated by FACADE_LOG_OPS) --- */

#if FACADE_LOG_OPS
#define log_ops(...) facade_log_write(7, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_ops(...) ((void)0)
#endif

/* --- DB event logging (gated by FACADE_LOG_DB) --- */

#ifndef FACADE_LOG_DB
#define FACADE_LOG_DB 0
#endif

#if FACADE_LOG_DB
#define log_db(...) facade_log_write(8, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_db(...) ((void)0)
#endif

#endif /* FACADE_LOG_H */
