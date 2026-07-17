#ifndef MASQUE_LOG_H
#define MASQUE_LOG_H

#include <stdio.h>

/*
 * Compile-time control:
 *   MASQUE_LOG_LEVEL  0=off 1=error 2=warn 3=info 4=debug 5=trace
 *   MASQUE_LOG_COLOR  1=ANSI colors (default), 0=plain
 *   MASQUE_LOG_FILE   define to log to file only (no stderr)
 *   MASQUE_LOG_TESTING  define for tests: log_init(NULL) → tests/tmp/masque.log
 *                       masque/src tests live in masque/tests/
 *                       apps/facades/tests live in tests/ (repo root)
 *                       All test logs go to tests/tmp/
 *   MASQUE_LOG_TIME   1=prepend microsecond timestamps
 *   MASQUE_LOG_IPC    1=enable log_ipc() messages (send/recv/drain)
 *   MASQUE_LOG_OPS    1=enable log_ops() messages (opcode emit/parse)
 */

#ifndef MASQUE_LOG_LEVEL
#define MASQUE_LOG_LEVEL 4
#endif

#ifndef MASQUE_LOG_COLOR
#define MASQUE_LOG_COLOR 1
#endif

#ifndef MASQUE_LOG_TIME
#define MASQUE_LOG_TIME 0
#endif

#ifndef MASQUE_LOG_IPC
#define MASQUE_LOG_IPC 0
#endif

#ifndef MASQUE_LOG_OPS
#define MASQUE_LOG_OPS 0
#endif

#define MASQUE_LVL_OFF   0
#define MASQUE_LVL_ERROR 1
#define MASQUE_LVL_WARN  2
#define MASQUE_LVL_INFO  3
#define MASQUE_LVL_DEBUG 4
#define MASQUE_LVL_TRACE 5

/* --- Internal state --- */

#ifdef MASQUE_LOG_FILE
extern FILE *masque_log_fp;
extern int masque_log_stderr;
#endif

/* --- Log functions (implemented in com/log.c) --- */

void masque_log_write(int level, const char *file, int line,
                      const char *fmt, ...);

#ifdef MASQUE_LOG_FILE
void masque_log_open(const char *path);
void masque_log_close(void);
#ifdef MASQUE_LOG_TESTING
#include <sys/stat.h>
#define log_init(path) do { \
	mkdir("log", 0755); \
	masque_log_open((path) ? (path) : "log/masque.log"); \
} while(0)
#else
#define log_init(path) masque_log_open(path)
#endif
#define log_close()    masque_log_close()
#endif

/* --- Public macros --- */

#if MASQUE_LOG_LEVEL >= 1
#define log_error(...) masque_log_write(MASQUE_LVL_ERROR, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_error(...) ((void)0)
#endif

#if MASQUE_LOG_LEVEL >= 2
#define log_warn(...)  masque_log_write(MASQUE_LVL_WARN,  __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_warn(...)  ((void)0)
#endif

#if MASQUE_LOG_LEVEL >= 3
#define log_info(...)  masque_log_write(MASQUE_LVL_INFO,  __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_info(...)  ((void)0)
#endif

#if MASQUE_LOG_LEVEL >= 4
#define log_debug(...) masque_log_write(MASQUE_LVL_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_debug(...) ((void)0)
#endif

#if MASQUE_LOG_LEVEL >= 5
#define log_trace(...) masque_log_write(MASQUE_LVL_TRACE, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_trace(...) ((void)0)
#endif

/* --- Debug helpers (no-oped when MASQUE_LOG_LEVEL < 4) --- */

#if MASQUE_LOG_LEVEL >= 4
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

/* --- IPC event logging (gated by MASQUE_LOG_IPC) --- */

#if MASQUE_LOG_IPC
#define log_ipc(...) masque_log_write(6, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_ipc(...) ((void)0)
#endif

/* --- OPS event logging (gated by MASQUE_LOG_OPS) --- */

#if MASQUE_LOG_OPS
#define log_ops(...) masque_log_write(7, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_ops(...) ((void)0)
#endif

/* --- DB event logging (gated by MASQUE_LOG_DB) --- */

#ifndef MASQUE_LOG_DB
#define MASQUE_LOG_DB 0
#endif

#if MASQUE_LOG_DB
#define log_db(...) masque_log_write(8, __FILE__, __LINE__, __VA_ARGS__)
#else
#define log_db(...) ((void)0)
#endif

#endif /* MASQUE_LOG_H */
