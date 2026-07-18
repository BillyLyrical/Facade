/* log.c */
/* Centralized logging implementation */

#include "../log.h"
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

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

/* --- Log write implementation --- */

#if FACADE_LOG_LEVEL > 0
void facade_log_write(int level, const char *file, int line,
                      const char *fmt, ...) {
	const char *lname;
	const char *color = "";

	switch (level) {
	case FACADE_LVL_ERROR:
		lname = "ERR";
#if FACADE_LOG_COLOR
		color = "\033[31m";
#endif
		break;
	case FACADE_LVL_WARN:
		lname = "WRN";
#if FACADE_LOG_COLOR
		color = "\033[33m";
#endif
		break;
	case FACADE_LVL_INFO:
		lname = "INF";
#if FACADE_LOG_COLOR
		color = "\033[36m";
#endif
		break;
	case FACADE_LVL_DEBUG:
		lname = "DBG";
#if FACADE_LOG_COLOR
		color = "\033[32m";
#endif
		break;
	case FACADE_LVL_TRACE:
		lname = "TRC";
#if FACADE_LOG_COLOR
		color = "\033[90m";
#endif
		break;
	case 6:
		lname = "IPC";
#if FACADE_LOG_COLOR
		color = "\033[35m";
#endif
		break;
	case 7:
		lname = "OPS";
#if FACADE_LOG_COLOR
		color = "\033[36m";
#endif
		break;
	case 8:
		lname = "DB";
#if FACADE_LOG_COLOR
		color = "\033[33m";
#endif
		break;
	default:
		lname = "???";
		break;
	}

	va_list ap;

#ifndef FACADE_LOG_FILE
#if FACADE_LOG_COLOR
#if FACADE_LOG_TIME
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	fprintf(stderr, "\033[90m%ld.%06ld\033[0m %s[%s]\033[0m %s:%d: ",
	        (long)ts.tv_sec, ts.tv_nsec / 1000, color, lname, file, line);
#else
	fprintf(stderr, "%s[%s]\033[0m %s:%d: ", color, lname, file, line);
#endif
#else
#if FACADE_LOG_TIME
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	fprintf(stderr, "%ld.%06ld [%s] %s:%d: ",
	        (long)ts.tv_sec, ts.tv_nsec / 1000, lname, file, line);
#else
	fprintf(stderr, "[%s] %s:%d: ", lname, file, line);
#endif
#endif
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fprintf(stderr, "\n");
#else
	if (facade_log_fp) {
#if FACADE_LOG_TIME
		struct timespec fts;
		clock_gettime(CLOCK_MONOTONIC, &fts);
		fprintf(facade_log_fp, "%ld.%06ld [%s] %s:%d: ",
		        (long)fts.tv_sec, fts.tv_nsec / 1000, lname, file, line);
#else
		fprintf(facade_log_fp, "[%s] %s:%d: ", lname, file, line);
#endif
		va_start(ap, fmt);
		vfprintf(facade_log_fp, fmt, ap);
		va_end(ap);
		fprintf(facade_log_fp, "\n");
	}
	if (facade_log_stderr) {
		va_list ap2;
		fprintf(stderr, "[%s] %s:%d: ", lname, file, line);
		va_start(ap2, fmt);
		vfprintf(stderr, fmt, ap2);
		va_end(ap2);
		fprintf(stderr, "\n");
	}
#endif
}
#endif /* FACADE_LOG_LEVEL > 0 */
