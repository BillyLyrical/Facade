/* TEMPORARY Bug-5 debug tags — strip after the face-var buffer fix.
 * See apps/demonstrator/bug_analysis.md §4. One process-local FILE* per
 * .so/exe, all append to $VAR_DEBUG_LOG (default /tmp/var-debug.log).
 * Line: <unix_ms> <pid> <TAG> ...
 */
#ifndef VAR_DEBUG_H
#define VAR_DEBUG_H

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/time.h>
#include <unistd.h>

static inline void vd(const char *fmt, ...)
{
	static FILE *fp;
	if (!fp) {
		const char *p = getenv("VAR_DEBUG_LOG");
		fp = fopen(p ? p : "/tmp/var-debug.log", "a");
		if (!fp)
			return;
		setvbuf(fp, NULL, _IOLBF, 0);
	}
	struct timeval tv;
	gettimeofday(&tv, NULL);
	va_list ap;
	va_start(ap, fmt);
	fprintf(fp, "%ld%03ld %ld ", (long)tv.tv_sec, (long)(tv.tv_usec / 1000),
	        (long)getpid());
	vfprintf(fp, fmt, ap);
	fputc('\n', fp);
	va_end(ap);
}

#endif /* VAR_DEBUG_H */
