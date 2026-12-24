/* log.c — libfacade-log.so, the one log leaf (logging.md §1).
 *
 * One state per process by construction: the exe and every .so link this
 * shared library, so `facade_log_fp` is unique at runtime. This is the fix
 * for the old libipc.a/--exclude-libs split that silently dropped lines.
 *
 * Write path rules (fail-dead): no alloc, no locks, no recursion. fopen
 * failure prints one stderr notice then drops forever. A mid-run write
 * failure trips a circuit breaker (close, stop). A broken log costs one
 * failed write — the process stays alive, deaf not dead.
 */

#define _POSIX_C_SOURCE 200809L
#include "../log.h"

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* stderr color is an implementation detail of the CLI sink. */
#ifndef FACADE_LOG_COLOR
#define FACADE_LOG_COLOR 1
#endif

/* --- Process-wide state --- */

enum { MODE_UNINIT = 0, MODE_FILE, MODE_DEAD };

/* Sized so path derivation + ".YYYY-MM-DD" never truncates. */
#define LOG_PATH_MAX 1024

static FILE *g_fp = NULL;
static int g_fp_stdio = 0;        /* 1 = stdout/stderr borrowed, never fclose */
static int g_mode = MODE_UNINIT;
static int g_level =
#ifdef FACADE_LOG_TESTING
	4
#else
	2
#endif
	;
static unsigned g_session = 0;
static char g_path[LOG_PATH_MAX];
static int g_level_set = 0;       /* explicit set_level wins over spawn env */
static int g_roll_mode = 0;       /* 0 off, 1 daily */
static int g_roll_keep = 0;       /* days; 0 = forever */
static int g_roll_yday = -1;      /* yday the current file belongs to */
static int g_roll_year = -1;

/* Close the sink without ever fclose'ing a borrowed stdio stream. */
static void close_fp(void)
{
	if (g_fp && !g_fp_stdio)
		fclose(g_fp);
	g_fp = NULL;
	g_fp_stdio = 0;
}

void facade_log_set_session(unsigned session_id)
{
	g_session = session_id;
}

void facade_log_set_level(int level)
{
	if (level < FACADE_LVL_OFF) level = FACADE_LVL_OFF;
	if (level > FACADE_LVL_TRACE) level = FACADE_LVL_TRACE;
	g_level = level;
	g_level_set = 1;
}

int facade_log_get_level(void)
{
	return g_level;
}

void facade_log_set_rollover(int mode, int retention_days)
{
	g_roll_mode = (mode == 1) ? 1 : 0;
	g_roll_keep = retention_days > 0 ? retention_days : 0;
}

void facade_log_get_rollover(int *mode, int *retention_days)
{
	if (mode) *mode = g_roll_mode;
	if (retention_days) *retention_days = g_roll_keep;
}

/* --- Path derivation (log_init(NULL)) --- */

/* argv[0] basename via /proc/self/exe — no argv plumbing, works for
 * every binary and every .so-loaded copy. */
static void prog_basename(char *out, size_t cap)
{
	char buf[LOG_PATH_MAX];
	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	if (n <= 0) {
		snprintf(out, cap, "unknown");
		return;
	}
	buf[n] = '\0';
	const char *base = strrchr(buf, '/');
	base = base ? base + 1 : buf;
	snprintf(out, cap, "%s", base);
}

static void derive_path(char *out, size_t cap)
{
#ifdef FACADE_LOG_TESTING
	/* Test binaries run with cwd == test/<name>/, so relative log/
	 * lands in test/<name>/log/ as the policy requires. */
	mkdir("log", 0755);
	snprintf(out, cap, "log/facade.log");
#else
	const char *home = getenv("FACADE_HOME");
	char home_buf[LOG_PATH_MAX];
	if (!home || !*home) {
		const char *h = getenv("HOME");
		snprintf(home_buf, sizeof(home_buf), "%s/.facade", h ? h : "/tmp");
		home = home_buf;
	}
	char name[256];
	prog_basename(name, sizeof(name));
	/* mkdir is single-level: make home then home/log. */
	mkdir(home, 0755);
	snprintf(out, cap, "%s/log", home);
	mkdir(out, 0755);
	snprintf(out, cap, "%s/log/%s.log", home, name);
#endif
}

/* --- Open / close --- */

void facade_log_open(const char *path)
{
	if (g_mode == MODE_FILE) return;

	/* Spawn-time push (logging.md): facaded sets FACADE_LOG_LEVEL in the
	 * spawn environment. An explicit facade_log_set_level still wins. */
	if (!g_level_set) {
		const char *env = getenv("FACADE_LOG_LEVEL");
		if (env && *env) {
			int lv = atoi(env);
			if (lv >= FACADE_LVL_OFF && lv <= FACADE_LVL_TRACE)
				g_level = lv;
		}
	}

	/* Host sink override (logging.md §squiz): squiz exports
	 * FACADE_LOG_PATH=stdout|stderr so children still go through this
	 * leaf but land on the inherited stream — no $FACADE_HOME/log/
	 * namespace, no broker. Any other value is taken as a file path.
	 * An explicit log_init(path) always wins (checked only when !path). */
	char derived[LOG_PATH_MAX];
	if (!path) {
		const char *env = getenv("FACADE_LOG_PATH");
		if (env && *env && strcmp(env, "stdout") == 0) {
			g_fp = stdout;
			g_fp_stdio = 1;
			g_mode = MODE_FILE;
			g_path[0] = '\0';   /* stream sink: no rollover path */
			setvbuf(g_fp, NULL, _IOLBF, 0);
			return;
		}
		if (env && *env && strcmp(env, "stderr") == 0) {
			g_fp = stderr;
			g_fp_stdio = 1;
			g_mode = MODE_FILE;
			g_path[0] = '\0';
			setvbuf(g_fp, NULL, _IOLBF, 0);
			return;
		}
		if (env && *env)
			path = env;
		else {
			derive_path(derived, sizeof(derived));
			path = derived;
		}
	}

	snprintf(g_path, sizeof(g_path), "%s", path);
	g_fp = fopen(g_path, "a");
	if (!g_fp) {
		/* One notice, then silent drop — never stderr-spam an app. */
		fprintf(stderr, "facade-log: cannot open %s: %s (logging off)\n",
		        g_path, strerror(errno));
		g_mode = MODE_DEAD;
		return;
	}
	setvbuf(g_fp, NULL, _IOLBF, 0);
	g_mode = MODE_FILE;

	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	g_roll_yday = tm.tm_yday;
	g_roll_year = tm.tm_year;
}

void facade_log_close(void)
{
	close_fp();
	g_mode = MODE_UNINIT;
	g_path[0] = '\0';
}

/* --- Daily rollover (lazy, on write) --- */

/* Stamp the rotated file with the day the content belongs to (the day
 * the file was opened), not the day of the roll — 00:00:01 on Jan 2
 * renames foo.log → foo.log.2026-01-01. */
static void roll_prune(void)
{
	if (g_roll_keep <= 0 || !g_path[0]) return;

	/* Retention is measured in days behind today. */
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	long today = (long)tm.tm_year * 1000 + tm.tm_yday;

	char dir[LOG_PATH_MAX], prefix[LOG_PATH_MAX];
	snprintf(dir, sizeof(dir), "%s", g_path);
	char *slash = strrchr(dir, '/');
	if (slash) {
		*slash = '\0';
		snprintf(prefix, sizeof(prefix), "%s.", slash + 1);
	} else {
		snprintf(dir, sizeof(dir), ".");
		snprintf(prefix, sizeof(prefix), "%s.", g_path);
	}
	/* Dated files are "<name>.log.YYYY-MM-DD". */

	DIR *d = opendir(dir);
	if (!d) return;
	struct dirent *e;
	while ((e = readdir(d)) != NULL) {
		if (strncmp(e->d_name, prefix, strlen(prefix)) != 0) continue;
		const char *ds = e->d_name + strlen(prefix);
		int y, m, dd;
		if (sscanf(ds, "%d-%d-%d", &y, &m, &dd) != 3) continue;
		/* yday of that date is overkill; compare on the packed key. */
		struct tm t2;
		memset(&t2, 0, sizeof(t2));
		t2.tm_year = y - 1900;
		t2.tm_mon = m - 1;
		t2.tm_mday = dd;
		t2.tm_isdst = -1;
		if (mktime(&t2) == (time_t)-1) continue;
		long that = (long)t2.tm_year * 1000 + t2.tm_yday;
		if (today - that >= g_roll_keep) {
			char full[LOG_PATH_MAX];
			snprintf(full, sizeof(full), "%s/%s", dir, e->d_name);
			unlink(full);
		}
	}
	closedir(d);
}

static void roll_daily(void)
{
	if (g_roll_mode != 1 || !g_fp || !g_path[0]) return;

	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	if (tm.tm_yday == g_roll_yday && tm.tm_year == g_roll_year)
		return;

	/* g_roll_yday is a yday, not a month/day — recover the date from
	 * the day the file belongs to via the stored yday/year. */
	char dated[LOG_PATH_MAX + 16];
	struct tm t2;
	memset(&t2, 0, sizeof(t2));
	t2.tm_year = g_roll_year;
	t2.tm_yday = g_roll_yday;
	t2.tm_isdst = -1;
	time_t t = mktime(&t2);
	if (t == (time_t)-1) t = now;
	struct tm d2;
	localtime_r(&t, &d2);
	snprintf(dated, sizeof(dated), "%s.%04d-%02d-%02d",
	         g_path, d2.tm_year + 1900, d2.tm_mon + 1, d2.tm_mday);

	fclose(g_fp);
	g_fp = NULL;
	if (rename(g_path, dated) != 0) {
		/* Keep the old file rather than lose it — reopen append. */
		g_fp = fopen(g_path, "a");
		if (!g_fp) g_mode = MODE_DEAD;
		else setvbuf(g_fp, NULL, _IOLBF, 0);
		return;
	}
	g_fp = fopen(g_path, "a");
	if (!g_fp) {
		g_mode = MODE_DEAD;
		return;
	}
	setvbuf(g_fp, NULL, _IOLBF, 0);
	g_roll_yday = tm.tm_yday;
	g_roll_year = tm.tm_year;
	roll_prune();
}

/* --- Emit --- */

static const char *level_name(int level)
{
	switch (level) {
	case FACADE_LVL_ERROR: return "ERR";
	case FACADE_LVL_WARN:  return "WRN";
	case FACADE_LVL_INFO:  return "INF";
	case FACADE_LVL_DEBUG: return "DBG";
	case FACADE_LVL_TRACE: return "TRC";
	case FACADE_LVL_IPC:   return "IPC";
	case FACADE_LVL_OPS:   return "OPS";
	case FACADE_LVL_DB:    return "DB";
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

	if (g_session)
		n = snprintf(where, sizeof(where), "[%d s%u] %s:%d: ",
		             (int)getpid(), g_session, file, line);
	else
		n = snprintf(where, sizeof(where), "[%d] %s:%d: ",
		             (int)getpid(), file, line);
	if (n < 0 || (size_t)n >= sizeof(where))
		snprintf(where, sizeof(where), "[%d] ?:0: ", (int)getpid());

	n = snprintf(out, cap, "%s %s %s", stamp, level_name(level), where);
	if (n < 0 || (size_t)n >= cap)
		out[cap - 1] = '\0';
}

static void emit(FILE *fp, int level, const char *file, int line,
                 const char *fmt, va_list ap)
{
	char prefix[224];

	format_prefix(prefix, sizeof(prefix), level, file, line);
	if (fputs(prefix, fp) < 0) goto fail;
	if (vfprintf(fp, fmt, ap) < 0) goto fail;
	if (fputc('\n', fp) < 0) goto fail;
	/* Warnings and up are crash breadcrumbs — don't sit in a buffer. */
	if (level <= FACADE_LVL_WARN)
		fflush(fp);
	return;
fail:
	/* Circuit breaker: one failed write, then stop. Never abort. */
	close_fp();
	g_mode = MODE_DEAD;
}

void facade_log_write(int level, const char *file, int line,
                      const char *fmt, ...)
{
	va_list ap;

	/* Channels are debug-grade: IPC/OPS/DB sit above trace and only
	 * emit when the runtime level is at least debug. */
	int gate = (level >= FACADE_LVL_IPC) ? FACADE_LVL_DEBUG : level;
	if (gate > g_level) return;

	if (g_mode == MODE_DEAD) return;

	if (g_mode == MODE_FILE) {
		if (!g_fp) return;
		roll_daily();
		if (!g_fp) return;
		va_start(ap, fmt);
		emit(g_fp, level, file, line, fmt, ap);
		va_end(ap);
		return;
	}

	/* Unopened: CLI tools and tests that never call log_init. stderr
	 * is their contract (logging.md — pipes, not daemons). */
#if FACADE_LOG_COLOR
	{
		const char *color = "";
		switch (level) {
		case FACADE_LVL_ERROR: color = "\033[31m"; break;
		case FACADE_LVL_WARN:  color = "\033[33m"; break;
		case FACADE_LVL_INFO:  color = "\033[36m"; break;
		case FACADE_LVL_DEBUG: color = "\033[32m"; break;
		case FACADE_LVL_TRACE: color = "\033[90m"; break;
		case FACADE_LVL_IPC:   color = "\033[35m"; break;
		case FACADE_LVL_OPS:   color = "\033[36m"; break;
		case FACADE_LVL_DB:    color = "\033[33m"; break;
		default: break;
		}
		fputs(color, stderr);
	}
#endif
	va_start(ap, fmt);
	emit(stderr, level, file, line, fmt, ap);
	va_end(ap);
#if FACADE_LOG_COLOR
	fputs("\033[0m", stderr);
#endif
}
