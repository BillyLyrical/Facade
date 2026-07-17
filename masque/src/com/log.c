/* log.c */
/* Centralized logging implementation */

#include "../log.h"
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

/* --- File logging state --- */

#ifdef MASQUE_LOG_FILE
FILE *masque_log_fp = NULL;
int masque_log_stderr = 0;

void masque_log_open(const char *path) {
	if (!masque_log_fp) {
		masque_log_fp = fopen(path, "a");
		if (masque_log_fp) setvbuf(masque_log_fp, NULL, _IOLBF, 0);
	}
}

void masque_log_close(void) {
	if (masque_log_fp) { fclose(masque_log_fp); masque_log_fp = NULL; }
}
#endif

/* --- Log write implementation --- */

#if MASQUE_LOG_LEVEL > 0
void masque_log_write(int level, const char *file, int line,
                      const char *fmt, ...) {
	const char *lname;
	const char *color = "";

	switch (level) {
	case MASQUE_LVL_ERROR:
		lname = "ERR";
#if MASQUE_LOG_COLOR
		color = "\033[31m";
#endif
		break;
	case MASQUE_LVL_WARN:
		lname = "WRN";
#if MASQUE_LOG_COLOR
		color = "\033[33m";
#endif
		break;
	case MASQUE_LVL_INFO:
		lname = "INF";
#if MASQUE_LOG_COLOR
		color = "\033[36m";
#endif
		break;
	case MASQUE_LVL_DEBUG:
		lname = "DBG";
#if MASQUE_LOG_COLOR
		color = "\033[32m";
#endif
		break;
	case MASQUE_LVL_TRACE:
		lname = "TRC";
#if MASQUE_LOG_COLOR
		color = "\033[90m";
#endif
		break;
	case 6:
		lname = "IPC";
#if MASQUE_LOG_COLOR
		color = "\033[35m";
#endif
		break;
	case 7:
		lname = "OPS";
#if MASQUE_LOG_COLOR
		color = "\033[36m";
#endif
		break;
	case 8:
		lname = "DB";
#if MASQUE_LOG_COLOR
		color = "\033[33m";
#endif
		break;
	default:
		lname = "???";
		break;
	}

	va_list ap;

#ifndef MASQUE_LOG_FILE
#if MASQUE_LOG_COLOR
#if MASQUE_LOG_TIME
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	fprintf(stderr, "\033[90m%ld.%06ld\033[0m %s[%s]\033[0m %s:%d: ",
	        (long)ts.tv_sec, ts.tv_nsec / 1000, color, lname, file, line);
#else
	fprintf(stderr, "%s[%s]\033[0m %s:%d: ", color, lname, file, line);
#endif
#else
#if MASQUE_LOG_TIME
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
	if (masque_log_fp) {
#if MASQUE_LOG_TIME
		struct timespec fts;
		clock_gettime(CLOCK_MONOTONIC, &fts);
		fprintf(masque_log_fp, "%ld.%06ld [%s] %s:%d: ",
		        (long)fts.tv_sec, fts.tv_nsec / 1000, lname, file, line);
#else
		fprintf(masque_log_fp, "[%s] %s:%d: ", lname, file, line);
#endif
		va_start(ap, fmt);
		vfprintf(masque_log_fp, fmt, ap);
		va_end(ap);
		fprintf(masque_log_fp, "\n");
	}
	if (masque_log_stderr) {
		va_list ap2;
		fprintf(stderr, "[%s] %s:%d: ", lname, file, line);
		va_start(ap2, fmt);
		vfprintf(stderr, fmt, ap2);
		va_end(ap2);
		fprintf(stderr, "\n");
	}
#endif
}
#endif /* MASQUE_LOG_LEVEL > 0 */
