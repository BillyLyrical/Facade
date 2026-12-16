/* log.c */
/* Centralized logging implementation
 *
 * Line: 2026-12-13T16:39:01.123 INF [pid sN] file:line: msg
 * Wall-clock ts orders events across files; pid separates restarts when
 * a log is appended; session ties lines to a facaded session. */

#include "../log.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Process-wide log session tag (documented C3 exception — not seat state).
 * One process, one tag; set once from the host after connect. */
static unsigned g_log_session = 0;

void facade_log_set_session(unsigned session_id)
{
	g_log_session = session_id;
}

/* --- File logging state --- */

#ifdef FACADE_LOG_FILE
FILE *facade_log_fp = NULL;
int facade_log_stderr = 0;

void facade_log_open(const char *path) {
	if (!facade_log_fp) {
		facade_log_fp = fopen(path, "a");
		if (facade_log_fp) setvbuf(facade_log_fp, NULL, _IOLBF, 0);
	}
}

void facade_log_close(void) {
	if (facade_log_fp) { fclose(facade_log_fp); facade_log_fp = NULL; }
}
#endif

/* --- Prefix: TS LEVEL [pid sN] file:line: --- */

static const char *level_name(int level)
{
	switch (level) {
	case FACADE_LVL_ERROR: return "ERR";
	case FACADE_LVL_WARN:  return "WRN";
	case FACADE_LVL_INFO:  return "INF";
	case FACADE_LVL_DEBUG: return "DBG";
	case FACADE_LVL_TRACE: return "TRC";
	case 6:                return "IPC";
	case 7:                return "OPS";
	case 8:                return "DB";
	default:               return "???";
	}
}

static void format_prefix(char *out, size_t cap, int level,
                          const char *file, int line)
{
	struct timespec ts;
	struct tm tm;
	char stamp[32];
	char where[160];
	int n;

	clock_gettime(CLOCK_REALTIME, &ts);
	localtime_r(&ts.tv_sec, &tm);
	n = snprintf(stamp, sizeof(stamp),
	             "%04d-%02d-%02dT%02d:%02d:%02d.%03ld",
	             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
	             tm.tm_hour, tm.tm_min, tm.tm_sec,
	             ts.tv_nsec / 1000000L);
	if (n < 0 || (size_t)n >= sizeof(stamp))
		snprintf(stamp, sizeof(stamp), "?");

	if (g_log_session)
		n = snprintf(where, sizeof(where), "[%d s%u] %s:%d: ",
		             (int)getpid(), g_log_session, file, line);
	else
		n = snprintf(where, sizeof(where), "[%d] %s:%d: ",
		             (int)getpid(), file, line);
	if (n < 0 || (size_t)n >= sizeof(where))
		snprintf(where, sizeof(where), "[%d] ?:0: ", (int)getpid());

	n = snprintf(out, cap, "%s %s %s", stamp, level_name(level), where);
	if (n < 0 || (size_t)n >= cap)
		out[cap - 1] = '\0';
}

/* --- Log write --- */

#if FACADE_LOG_LEVEL > 0
static void emit(FILE *fp, int level, const char *file, int line,
                 const char *fmt, va_list ap)
{
	char prefix[224];

	format_prefix(prefix, sizeof(prefix), level, file, line);
	fputs(prefix, fp);
	vfprintf(fp, fmt, ap);
	fputc('\n', fp);
	/* Warnings and up are crash breadcrumbs — don't sit in a buffer. */
	if (level <= FACADE_LVL_WARN)
		fflush(fp);
}

void facade_log_write(int level, const char *file, int line,
                      const char *fmt, ...) {
	va_list ap;

#ifdef FACADE_LOG_FILE
	if (facade_log_fp) {
		va_start(ap, fmt);
		emit(facade_log_fp, level, file, line, fmt, ap);
		va_end(ap);
	}
	if (facade_log_stderr) {
		va_start(ap, fmt);
		emit(stderr, level, file, line, fmt, ap);
		va_end(ap);
	}
#else
#if FACADE_LOG_COLOR
	const char *color = "";
	switch (level) {
	case FACADE_LVL_ERROR: color = "\033[31m"; break;
	case FACADE_LVL_WARN:  color = "\033[33m"; break;
	case FACADE_LVL_INFO:  color = "\033[36m"; break;
	case FACADE_LVL_DEBUG: color = "\033[32m"; break;
	case FACADE_LVL_TRACE: color = "\033[90m"; break;
	case 6:                color = "\033[35m"; break;
	case 7:                color = "\033[36m"; break;
	case 8:                color = "\033[33m"; break;
	default: break;
	}
	fputs(color, stderr);
#endif
	va_start(ap, fmt);
	emit(stderr, level, file, line, fmt, ap);
	va_end(ap);
#if FACADE_LOG_COLOR
	fputs("\033[0m", stderr);
#endif
#endif
}
#endif /* FACADE_LOG_LEVEL > 0 */
