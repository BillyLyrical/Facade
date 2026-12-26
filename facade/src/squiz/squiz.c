/* squiz.c */
/* One-shot facade runtime — a policy shell over libfacade-broker.
 *
 * Mechanism (parse/emit, surface SM, FACE_HELLO/NEW_SURFACE/OK_SURFACE,
 * var bridge) lives in libfacade-broker. This file is CLI + file policy:
 * which face, which blueprint, which style, which i18n file, how to spawn.
 * Preview mode uses libfacade-bind as an in-process app so the mechanism
 * still runs its REGISTER → face handoff with no separate logic binary.
 */

#define _POSIX_C_SOURCE 200809L
#include "../log.h"
#include "../broker/broker.h"
#include "../bind/bind.h"
#include "../com/wire.h"
#include "../broker/parse/parser.h"
#include "../broker/parse/lint.h"
#include "../broker/parse/reverse_opcodes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <spawn.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>

extern char **environ;

/* --- Signals --- */

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_reload;

static void sighandler(int sig) {
	if (sig == SIGHUP)
		g_reload = 1;
	else
		g_running = 0;
}

/* --- File helpers --- */

static char *read_file(const char *path, uint32_t *out_len) {
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) { fclose(f); return NULL; }
	char *buf = malloc((size_t)len + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, (size_t)len, f);
	buf[n] = '\0';
	fclose(f);
	if (out_len) *out_len = (uint32_t)n;
	return buf;
}

/* --- File-based i18n lookup (no DB needed) --- */

#define I18N_MAX_KEY 256
#define I18N_MAX_VAL 2048

typedef struct {
	char **keys;
	char **values;
	uint32_t count;
	uint32_t cap;
} i18n_map_t;

static void i18n_map_init(i18n_map_t *m) {
	m->keys = NULL;
	m->values = NULL;
	m->count = 0;
	m->cap = 0;
}

static void i18n_map_add(i18n_map_t *m, const char *key, const char *val) {
	if (m->count >= m->cap) {
		uint32_t cap = m->cap ? m->cap * 2 : 16;
		char **kk = realloc(m->keys, cap * sizeof(char *));
		char **vv = realloc(m->values, cap * sizeof(char *));
		if (!kk || !vv) { free(kk); free(vv); return; }
		m->keys = kk;
		m->values = vv;
		m->cap = cap;
	}
	m->keys[m->count] = strdup(key);
	m->values[m->count] = strdup(val);
	m->count++;
}

static const char *i18n_map_lookup(const i18n_map_t *m, const char *key) {
	for (uint32_t i = 0; i < m->count; i++) {
		if (strcmp(m->keys[i], key) == 0)
			return m->values[i];
	}
	return NULL;
}

static void i18n_map_free(i18n_map_t *m) {
	for (uint32_t i = 0; i < m->count; i++) {
		free(m->keys[i]);
		free(m->values[i]);
	}
	free(m->keys);
	free(m->values);
}

/* TranslationLookupFn-compatible wrapper for i18n_map_t */
static const char *i18n_file_lookup(const char *source_lang, const char *target_lang,
                                    const char *string, void *ud) {
	(void)source_lang; (void)target_lang;
	return i18n_map_lookup((const i18n_map_t *)ud, string);
}

/* Parse a .i18n file into a map. Format:
 * [translations]
 * key = value
 * key += plural_value   (stored as "key+" → value)
 */
static int i18n_load_file(i18n_map_t *m, const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return -1;

	char line[4096];
	int section = -1;
	int count = 0;

	while (fgets(line, sizeof(line), f)) {
		char *p = line;
		while (*p && (*p == ' ' || *p == '\t')) p++;
		if (*p == '\0' || *p == '#') continue;

		if (*p == '[') {
			if (strstr(p, "[translations]")) section = 1;
			else if (strstr(p, "[locale]")) section = 0;
			continue;
		}
		if (section != 1) continue;

		const char *plus_eq = strstr(p, "+=");
		const char *eq = strchr(p, '=');
		const char *op = NULL;
		int is_plural = 0;

		if (plus_eq && (!eq || plus_eq < eq)) {
			op = plus_eq;
			is_plural = 1;
		} else if (eq) {
			op = eq;
		} else {
			continue;
		}

		int klen = (int)(op - p);
		while (klen > 0 && (p[klen-1] == ' ' || p[klen-1] == '\t')) klen--;
		if (klen <= 0 || klen >= I18N_MAX_KEY) continue;

		char key[I18N_MAX_KEY];
		memcpy(key, p, (size_t)klen);
		if (is_plural) key[klen++] = '+';
		key[klen] = '\0';

		const char *val = op + (is_plural ? 2 : 1);
		while (*val == ' ' || *val == '\t') val++;
		int vlen = (int)strlen(val);
		while (vlen > 0 && (val[vlen-1] == '\n' || val[vlen-1] == '\r'
		      || val[vlen-1] == ' ' || val[vlen-1] == '\t')) vlen--;
		if (vlen <= 0 || vlen >= I18N_MAX_VAL) continue;

		char value[I18N_MAX_VAL];
		memcpy(value, val, (size_t)vlen);
		value[vlen] = '\0';

		i18n_map_add(m, key, value);
		count++;
	}

	fclose(f);
	return count;
}

static void i18n_load_lang(i18n_map_t *m, const char *lang) {
	if (!lang || !lang[0]) return;
	const char *home = getenv("HOME");
	if (!home) return;
	char path[512];
	snprintf(path, sizeof(path), "%s/.facade/i18n/%s.i18n", home, lang);
	int n = i18n_load_file(m, path);
	if (n > 0)
		log_info("i18n: loaded %d entries from %s", n, path);
	else
		log_info("i18n: no entries from %s", path);
}

/* Scan ~/.facade/faces/<face>/styles/ (face package style dirs) for
 * style files and print to stderr */
static void show_stylesheets(void) {
	const char *home = getenv("HOME");
	if (!home) { fprintf(stderr, "no HOME set\n"); return; }

	char faces_dir[1024];
	snprintf(faces_dir, sizeof(faces_dir), "%s/.facade/faces", home);

	DIR *d = opendir(faces_dir);
	if (!d) {
		fprintf(stderr, "no stylesheets found at %s/\n", faces_dir);
		return;
	}

	int found = 0;
	struct dirent *ent;
	char path[2048];

	while ((ent = readdir(d)) != NULL) {
		if (ent->d_name[0] == '.') continue;
		snprintf(path, sizeof(path), "%s/%s/styles", faces_dir, ent->d_name);
		struct stat st;
		if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

		DIR *dd = opendir(path);
		if (!dd) continue;

		struct dirent *file;
		while ((file = readdir(dd)) != NULL) {
			if (file->d_name[0] == '.') continue;
			fprintf(stderr, "  %s/%s/styles/%s\n", faces_dir, ent->d_name, file->d_name);
			found++;
		}
		closedir(dd);
	}
	closedir(d);

	if (!found)
		fprintf(stderr, "no stylesheets found in %s/*/styles/\n", faces_dir);
}

/* --- Policy inputs, re-read on SIGHUP --- */

typedef struct {
	const char *face_path;
	const char *blueprint_path;
	const char *style_path;
	const char *i18n_lang;
	i18n_map_t i18n;
} squiz_inputs_t;

/* --- Broker policy hooks --- */

static int op_resolve_blueprint(void *ud, const char *app_identity,
                                const char *bp_name, char **out_text) {
	squiz_inputs_t *in = ud;
	(void)app_identity;
	(void)bp_name;
	/* One-shot harness: -b is the blueprint, re-read so SIGHUP picks up edits. */
	uint32_t len = 0;
	char *text = read_file(in->blueprint_path, &len);
	if (!text) return -1;
	*out_text = text;
	return 0;
}

static char *op_resolve_stylesheet(void *ud, const char *app_identity,
                                   const char *face_type,
                                   const uint8_t *dialects,
                                   uint8_t dialect_count,
                                   uint8_t *out_dialect,
                                   char *path_out, size_t path_cap) {
	squiz_inputs_t *in = ud;
	(void)app_identity;
	(void)face_type;
	(void)dialects;
	(void)dialect_count;
	if (path_out && path_cap) path_out[0] = '\0';
	if (!in->style_path) return NULL;
	uint32_t len = 0;
	char *text = read_file(in->style_path, &len);
	if (!text) return NULL;
	*out_dialect = STYLE_DIALECT_FACADE_KV;
	const char *ext = strrchr(in->style_path, '.');
	if (ext && strcmp(ext, ".css") == 0)
		*out_dialect = STYLE_DIALECT_CSS;
	else if (ext && strcmp(ext, ".qss") == 0)
		*out_dialect = STYLE_DIALECT_QSS;
	if (path_out && path_cap) {
		strncpy(path_out, in->style_path, path_cap - 1);
		path_out[path_cap - 1] = '\0';
	}
	return text;
}

static void op_apply_i18n(void *ud, const char *app_name,
                          const char *app_identity,
                          const char *face_type, void *tree) {
	squiz_inputs_t *in = ud;
	(void)app_name;
	(void)app_identity;
	(void)face_type;
	facade_translate((FacadeTree *)tree, "en",
	                 in->i18n_lang ? in->i18n_lang : "en",
	                 in->i18n.count > 0 ? i18n_file_lookup : NULL,
	                 in->i18n.count > 0 ? &in->i18n : NULL);
}

static const char *op_resolve_face(void *ud, const char *face_type) {
	squiz_inputs_t *in = ud;
	(void)face_type;
	return in->face_path;
}

static pid_t g_spawn_face_pid = -1;

static pid_t op_spawn_face(void *ud, const char *face_path,
                           char *const argv[]) {
	(void)ud;
	pid_t pid = -1;
	int rc = posix_spawn(&pid, face_path, NULL, NULL, argv, environ);
	if (rc != 0) {
		log_error("SPAWN: posix_spawn failed: %s", strerror(rc));
		return -1;
	}
	g_spawn_face_pid = pid;
	return pid;
}

/* --- CLI --- */

static void usage(const char *prog) {
	fprintf(stderr,
		"usage: %s -f <face> -b <blueprint.face> [-l <logic>] [-s <style.face-kv>] [-i <lang>] [-t <timeout_ms>] [-d <dir|path-XXXXXX.sock>] [-r] [-v] [--log-level N] [--log-stdout] [--lint] [--stats] [--show-stylesheets] [-- <logic-args...>]\n"
		"  -i <lang>       language for i18n (loads ~/.facade/i18n/<lang>.i18n)\n"
		"  -d <path>       socket dir or template: -d DIR, or -d PATH-XXXXXX.sock\n"
		"                  (X's expanded; logs face-uri/bind-uri for ssh -L)\n"
		"  --show-stylesheets  list available .face-kv stylesheets\n"
		"  --lint           parse/validate/lint only; exit 1 if any WARN\n"
		"  --stats          blueprint density stats (with -b; works with --lint)\n"
		"  -v              verbose: same as --log-level 4\n"
		"  --log-level N   0=off 1=err 2=warn 3=info 4=debug 5=trace\n"
		"                  (squiz + spawned children; default 2)\n"
		"  --log-stdout    spawned children log to stdout (default: stderr)\n",
		prog);
}

static pid_t spawn_child(const char *path, char **argv) {
	pid_t pid;
	int rc = posix_spawn(&pid, path, NULL, NULL, argv, environ);
	if (rc != 0) {
		log_error("spawn %s: %s", path, strerror(rc));
		return -1;
	}
	return pid;
}

/* --- Socket paths --- */
/* Flat pair under the established sock home:
 *   $FACADE_HOME/sock/squiz-<id>-face.sock
 *   $FACADE_HOME/sock/squiz-<id>-bind.sock
 * Same layout facaded uses (sock/{facaded,face}.sock) — no nested tmpdir.
 * The <id> stem exists because two live squizs must coexist (demo Phase A
 * runs narrator + countdown side by side) and a fixed name would collide.
 * Never a fixed path: /tmp UDS squatting is a real attack, and the demo
 * needs two instances. */

static void facade_home_path(char *out, size_t cap) {
	const char *fhome = getenv("FACADE_HOME");
	if (fhome && *fhome) {
		snprintf(out, cap, "%s", fhome);
		return;
	}
	const char *h = getenv("HOME");
	snprintf(out, cap, "%s/.facade", h ? h : "");
}

static int path_is_dir(const char *p) {
	struct stat st;
	return p && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Expand the last run of "XXXXXX" in tmpl with random [a-z0-9]. Pure —
 * creates nothing; nng bind()s the socket paths itself. We cannot use
 * mkstemp here: it insists on X's at the very end, and our names carry
 * a -face/-bind and .sock tail. */
static int expand_template(const char *tmpl, char *out, size_t cap) {
	const char *xs = tmpl ? strstr(tmpl, "XXXXXX") : NULL;
	if (!xs)
		return -1;
	size_t pre = (size_t)(xs - tmpl);
	if (pre + 6 >= cap)
		return -1;
	memcpy(out, tmpl, pre);

	unsigned char rnd[6];
	FILE *ur = fopen("/dev/urandom", "rb");
	if (!ur)
		return -1;
	size_t n = fread(rnd, 1, sizeof(rnd), ur);
	fclose(ur);
	if (n != sizeof(rnd))
		return -1;

	size_t w = pre;
	for (size_t i = 0; i < 6 && w + 1 < cap; i++) {
		static const char alnum[] = "abcdefghijklmnopqrstuvwxyz0123456789";
		out[w++] = alnum[rnd[i] % 36];
	}
	const char *post = xs + 6;
	size_t post_len = strlen(post);
	if (w + post_len + 1 > cap)
		return -1;
	memcpy(out + w, post, post_len + 1);
	return 0;
}

/* stem "…/squiz-abc123.sock" → …-face.sock + …-bind.sock
 * stem "…/squiz-abc123"      → …-face.sock + …-bind.sock */
static void stem_to_pair(const char *stem, char *face, char *bind, size_t cap) {
	size_t n = strlen(stem);
	const char *suffix = "";
	size_t base_len = n;
	if (n >= 5 && strcmp(stem + n - 5, ".sock") == 0) {
		suffix = ".sock";
		base_len = n - 5;
	}
	snprintf(face, cap, "%.*s-face%s", (int)base_len, stem, suffix);
	snprintf(bind, cap, "%.*s-bind%s", (int)base_len, stem, suffix);
}

/* Drop our two socket files. Never rmdir a shared dir (sock/ or a user -d
 * path) — nng bind()s the names, we only remove what we own. */
static void sock_cleanup(const char *face_sock, const char *bind_sock) {
	if (face_sock && *face_sock)
		unlink(face_sock);
	if (bind_sock && *bind_sock)
		unlink(bind_sock);
}

/* Resolve face/bind socket paths. `arg` is the -d value or NULL.
 *   -d DIR              → DIR must exist or be creatable; pair lands inside
 *   -d PATH-XXXXXX.sock → template; X's expanded, pair derived from stem
 *   no -d               → $FACADE_HOME/sock/ if home exists,
 *                         else $TMPDIR, else /tmp/
 * Returns 0 and logs face-uri/bind-uri (the return values for ssh -L
 * wrappers — never make a caller scrape a hidden tmpdir).
 */
static int resolve_sockets(const char *arg, char *face_out, char *bind_out, size_t cap) {
	char stem[512];
	int rc;

	if (arg && *arg) {
		if (strstr(arg, "XXXXXX")) {
			rc = expand_template(arg, stem, sizeof(stem));
			if (rc != 0) {
				log_error("-d template: cannot expand '%s'", arg);
				return -1;
			}
		} else {
			if (!path_is_dir(arg) && mkdir(arg, 0755) != 0 && errno != EEXIST) {
				log_error("-d mkdir %s: %s", arg, strerror(errno));
				return -1;
			}
			rc = snprintf(stem, sizeof(stem), "%s/squiz-XXXXXX.sock", arg);
			if (rc < 0 || (size_t)rc >= sizeof(stem)) {
				log_error("-d path too long");
				return -1;
			}
			char expanded[512];
			if (expand_template(stem, expanded, sizeof(expanded)) != 0) {
				log_error("-d: cannot expand stem under '%s'", arg);
				return -1;
			}
			memcpy(stem, expanded, sizeof(stem));
		}
	} else {
		char home[512];
		facade_home_path(home, sizeof(home));
		char base[512];
		if (path_is_dir(home)) {
			rc = snprintf(base, sizeof(base), "%s/sock", home);
			if (rc < 0 || (size_t)rc >= sizeof(base)) {
				log_error("sock dir path too long");
				return -1;
			}
			if (!path_is_dir(base) && mkdir(base, 0755) != 0 && errno != EEXIST) {
				log_error("mkdir %s: %s", base, strerror(errno));
				return -1;
			}
		} else {
			const char *tmp = getenv("TMPDIR");
			snprintf(base, sizeof(base), "%s",
			         (tmp && *tmp) ? tmp : "/tmp");
		}
		rc = snprintf(stem, sizeof(stem), "%s/squiz-XXXXXX.sock", base);
		if (rc < 0 || (size_t)rc >= sizeof(stem)) {
			log_error("sock path too long");
			return -1;
		}
		char expanded[512];
		if (expand_template(stem, expanded, sizeof(expanded)) != 0) {
			log_error("cannot expand stem under '%s'", base);
			return -1;
		}
		memcpy(stem, expanded, sizeof(stem));
	}

	stem_to_pair(stem, face_out, bind_out, cap);
	log_info("face-uri: unix://%s", face_out);
	log_info("bind-uri: unix://%s", bind_out);
	return 0;
}

/* --- Main --- */

int main(int argc, char **argv) {
	const char *face_path = NULL;
	const char *blueprint_path = NULL;
	const char *logic_path = NULL;
	const char *style_path = NULL;
	const char *i18n_lang = NULL;
	int timeout_ms = -1;
	int lint_only = 0;
	int show_stats = 0;
	int report = 0;
	int verbose = 0;
	int log_level = -1;       /* -1 = unset; -v / --log-level override */
	int log_stdout = 0;
	int show_styles = 0;
	const char *sock_arg = NULL;
	int logic_argc = 0;
	char **logic_argv = NULL;

	int logic_sep = 0;
	for (int i = 1; i < argc; i++) {
		if (logic_sep) {
			logic_argv = &argv[i];
			logic_argc = argc - i;
			break;
		}
		if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
			face_path = argv[++i];
		} else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
			blueprint_path = argv[++i];
		} else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
			logic_path = argv[++i];
		} else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
			style_path = argv[++i];
		} else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
			i18n_lang = argv[++i];
		} else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
			timeout_ms = atoi(argv[++i]);
		} else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
			sock_arg = argv[++i];
		} else if (strcmp(argv[i], "-r") == 0) {
			report = 1;
		} else if (strcmp(argv[i], "-v") == 0) {
			verbose = 1;
		} else if (strcmp(argv[i], "--log-level") == 0 && i + 1 < argc) {
			log_level = atoi(argv[++i]);
			if (log_level < FACADE_LVL_OFF || log_level > FACADE_LVL_TRACE) {
				fprintf(stderr, "error: --log-level must be 0..5\n");
				return 1;
			}
		} else if (strcmp(argv[i], "--log-stdout") == 0) {
			/* Children land on stdout instead of stderr (leaf
			 * FACADE_LOG_PATH). squiz's own lines stay on stderr. */
			log_stdout = 1;
		} else if (strcmp(argv[i], "--lint") == 0) {
			lint_only = 1;
		} else if (strcmp(argv[i], "--stats") == 0) {
			show_stats = 1;
		} else if (strcmp(argv[i], "--show-stylesheets") == 0) {
			show_styles = 1;
		} else if (strcmp(argv[i], "--") == 0) {
			logic_sep = 1;
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[i]);
			usage(argv[0]);
			return 1;
		}
	}

	if (show_styles) {
		show_stylesheets();
		return 0;
	}

	if (!face_path || !blueprint_path) {
		if ((lint_only || show_stats) && blueprint_path) {
			/* lint/stats mode: face not needed */
		} else {
			fprintf(stderr, "error: -f and -b are required\n");
			usage(argv[0]);
			return 1;
		}
	}

	log_init("/dev/stderr");
	/* -v is shorthand for --log-level 4; explicit --log-level wins if
	 * both are given. Default stays 2 (quiet). */
	if (verbose && log_level < 0)
		log_level = FACADE_LVL_DEBUG;
	if (log_level >= 0)
		log_set_level(log_level);
	log_info("squiz starting");

	/* Config+sink host for our children (logging.md §squiz): they still
	 * call log_init(NULL) into libfacade-log, but the leaf honors these
	 * env overrides — stream sink, no $FACADE_HOME/log/, no broker/DB.
	 * Children always match squiz's level (default 2, -v → 4). */
	setenv("FACADE_LOG_PATH", log_stdout ? "stdout" : "stderr", 1);
	{
		char lv[8];
		snprintf(lv, sizeof(lv), "%d", log_get_level());
		setenv("FACADE_LOG_LEVEL", lv, 1);
	}

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);
	signal(SIGHUP, sighandler);
	/* SIG_IGN on SIGCHLD auto-reaps children: waitpid then never returns
	 * their pids (ECHILD) and the main loop hangs after face+logic exit.
	 * Parent/shell may have inherited SIG_IGN — force default so we own reaping. */
	signal(SIGCHLD, SIG_DFL);

	/* Parse, optional --stats, validate/lint gate — no broker yet. */
	{
		uint32_t bp_len = 0;
		char *bp_text = read_file(blueprint_path, &bp_len);
		if (!bp_text) {
			log_error("cannot read blueprint: %s", blueprint_path);
			return 1;
		}
		const char *parse_err = NULL;
		int parse_line = 0, parse_col = 0;
		FacadeTree *tree = facade_parse(bp_text, NULL, &parse_err, &parse_line, &parse_col);
		if (!tree) {
			fprintf(stderr, "PARSE ERROR %d:%d: %s\n", parse_line, parse_col,
			        parse_err ? parse_err : "unknown");
			free(bp_text);
			return 1;
		}

		if (show_stats) {
			FacadeBlueprintStats st;
			facade_blueprint_stats(tree, &st);
			fprintf(stderr, "stats: widgets=%u props=%u windows=%u depth=%u\n",
			        st.widgets, st.props, st.windows, st.max_depth);
			if (st.busiest_children > 0)
				fprintf(stderr, "busiest: %s %d:%d children=%u\n",
				        widget_name(st.busiest_opcode), st.busiest_line,
				        st.busiest_col, st.busiest_children);
		}

		/* --stats alone: report only, no validate/lint gate */
		if (show_stats && !lint_only) {
			facade_tree_free(tree);
			free(bp_text);
			return 0;
		}

		FacadeErrorList errors = facade_validate(tree);
		if (errors.count > 0) {
			for (uint32_t i = 0; i < errors.count; i++) {
				fprintf(stderr, "VALIDATE ERROR %d:%d: %s\n",
				        errors.errors[i].line, errors.errors[i].col,
				        errors.errors[i].msg);
			}
			facade_error_free(errors);
			facade_tree_free(tree);
			free(bp_text);
			return 1;
		}
		facade_error_free(errors);

		FacadeErrorList warnings = facade_lint(tree, bp_text);
		free(bp_text);
		/* Lint is a gate (--lint) or an opt-in (-v / --log-level ≥4).
		 * Default runtime preview stays quiet — a11y style WARNs are
		 * not session failures. Still count for --lint exit. */
		int show_lint = lint_only || log_level >= FACADE_LVL_DEBUG;
		if (warnings.count > 0 && show_lint) {
			for (uint32_t i = 0; i < warnings.count; i++) {
				if (warnings.errors[i].line > 0)
					fprintf(stderr, "WARN %d:%d: %s\n",
					        warnings.errors[i].line, warnings.errors[i].col,
					        warnings.errors[i].msg);
				else
					fprintf(stderr, "WARN: %s\n", warnings.errors[i].msg);
			}
		}
		int warn_count = (int)warnings.count;
		facade_error_free(warnings);
		facade_tree_free(tree);
		/* --lint gates on warnings; runtime path continues below */
		if (lint_only)
			return warn_count > 0 ? 1 : 0;
	}

	/* Runtime: host of libfacade-broker. */
	squiz_inputs_t in = {
		.face_path = face_path,
		.blueprint_path = blueprint_path,
		.style_path = style_path,
		.i18n_lang = i18n_lang,
	};
	i18n_map_init(&in.i18n);
	i18n_load_lang(&in.i18n, i18n_lang);

	char face_sock[512], bind_sock[512], face_uri[640], bind_uri[640];
	if (resolve_sockets(sock_arg, face_sock, bind_sock, sizeof(face_sock)) != 0) {
		i18n_map_free(&in.i18n);
		return 1;
	}
	int rc = snprintf(face_uri, sizeof(face_uri), "unix://%s", face_sock);
	if (rc < 0 || (size_t)rc >= sizeof(face_uri)) {
		log_error("face uri truncated");
		i18n_map_free(&in.i18n);
		return 1;
	}
	rc = snprintf(bind_uri, sizeof(bind_uri), "unix://%s", bind_sock);
	if (rc < 0 || (size_t)rc >= sizeof(bind_uri)) {
		log_error("bind uri truncated");
		i18n_map_free(&in.i18n);
		return 1;
	}

	/* Children inherit our env — stage facade + nng libs under FACADE_HOME/lib. */
	const char *existing_ld = getenv("LD_LIBRARY_PATH");
	char fhome[512];
	facade_home_path(fhome, sizeof(fhome));
	char ld_path[2048];
	snprintf(ld_path, sizeof(ld_path), "%s/lib:%s",
	         fhome, existing_ld ? existing_ld : "");
	setenv("LD_LIBRARY_PATH", ld_path, 1);

	facade_broker_config_t bcfg;
	memset(&bcfg, 0, sizeof(bcfg));
	bcfg.cb_size = sizeof(bcfg);
	bcfg.bind_uri = bind_uri;
	bcfg.face_uri = face_uri;
	bcfg.close_grace_ms = 5000;
	bcfg.prompt_grace_ms = 30000;
	bcfg.face_kill_ms = 20000;
	bcfg.ops.resolve_blueprint = op_resolve_blueprint;
	bcfg.ops.resolve_stylesheet = op_resolve_stylesheet;
	bcfg.ops.apply_i18n = op_apply_i18n;
	bcfg.ops.resolve_face = op_resolve_face;
	bcfg.ops.spawn_face = op_spawn_face;
	bcfg.ops.ud = &in;

	facade_broker_t *broker = facade_broker_create(&bcfg);
	if (!broker) {
		log_error("broker create failed");
		i18n_map_free(&in.i18n);
		return 1;
	}
	if (facade_broker_start(broker) != 0) {
		log_error("broker start failed");
		facade_broker_free(broker);
		sock_cleanup(face_sock, bind_sock);
		i18n_map_free(&in.i18n);
		return 1;
	}

	pid_t logic_pid = -1;
	pid_t face_pid = -1;
	facade_bind_t *preview = NULL;

	if (logic_path) {
		setenv("FACADE_BROKER_URI", bind_uri, 1);
		char **argvv = malloc((size_t)(logic_argc + 2) * sizeof(char *));
		argvv[0] = strdup(logic_path);
		for (int i = 0; i < logic_argc; i++)
			argvv[i + 1] = strdup(logic_argv[i]);
		argvv[logic_argc + 1] = NULL;
		logic_pid = spawn_child(logic_path, argvv);
		for (int i = 0; argvv[i]; i++) free(argvv[i]);
		free(argvv);
		if (logic_pid < 0) {
			log_error("failed to spawn logic: %s", logic_path);
			facade_broker_stop(broker);
			facade_broker_free(broker);
			sock_cleanup(face_sock, bind_sock);
			i18n_map_free(&in.i18n);
			return 1;
		}
		log_info("logic: pid=%d", logic_pid);
	} else {
		/* Preview: in-process app drives REGISTER so the mechanism
		 * still owns emit + face handshake. Name register → resolve_blueprint
		 * so SIGHUP re-reads the -b file. */
		preview = facade_bind_connect(bind_uri);
		if (!preview) {
			log_error("preview connect failed");
			facade_broker_stop(broker);
			facade_broker_free(broker);
			sock_cleanup(face_sock, bind_sock);
			i18n_map_free(&in.i18n);
			return 1;
		}
		if (facade_bind_hello(preview, "squiz-preview", 0) != 0) {
			log_error("preview HELLO failed");
			facade_bind_disconnect(preview);
			facade_broker_stop(broker);
			facade_broker_free(broker);
			sock_cleanup(face_sock, bind_sock);
			i18n_map_free(&in.i18n);
			return 1;
		}
		for (int i = 0; i < 20; i++)
			facade_bind_poll(preview, 25);
		if (facade_bind_register(preview, "main") != 0) {
			log_error("preview REGISTER failed");
			facade_bind_disconnect(preview);
			facade_broker_stop(broker);
			facade_broker_free(broker);
			sock_cleanup(face_sock, bind_sock);
			i18n_map_free(&in.i18n);
			return 1;
		}
		log_info("preview: registered 'main'");
	}

	int preview_ms = (!logic_path && timeout_ms <= 0) ? 5000 : timeout_ms;
	int deadline_ms = timeout_ms;
	if (!logic_path && preview_ms > 0)
		deadline_ms = preview_ms;

	/* Preview has no logic child (logic_pid stays -1). Only a real logic
	 * exit ends the session early; preview relies on deadline_ms. */
	int logic_gone = 0;

	while (g_running) {
		facade_broker_poll(broker, 50);
		if (preview)
			facade_bind_poll(preview, 0);

		/* spawn_face runs inside broker_poll — pick up the pid it recorded */
		if (face_pid < 0 && g_spawn_face_pid > 0)
			face_pid = g_spawn_face_pid;

		/* Reap every exited child each tick — not just the first pid.
		 * Face may exit before logic; only logic exit ends the session. */
		for (;;) {
			int status;
			pid_t p = waitpid(-1, &status, WNOHANG);
			if (p <= 0) break;
			if (logic_pid > 0 && p == logic_pid) {
				log_info("logic exited (status=%d)", WEXITSTATUS(status));
				logic_gone = 1;
			} else if (face_pid > 0 && p == face_pid) {
				log_info("face exited (status=%d)", WEXITSTATUS(status));
				face_pid = -1;
				g_spawn_face_pid = -1;
			} else {
				log_debug("reaped stray child pid=%d", (int)p);
			}
		}

		/* Fallback: logic already auto-reaped (SIGCHLD=IGN elsewhere) or
		 * never recorded — detect death so the one-shot loop cannot spin. */
		if (!logic_gone && logic_pid > 0 && kill(logic_pid, 0) != 0 && errno == ESRCH) {
			log_info("logic no longer running (ESRCH)");
			logic_gone = 1;
		}
		if (logic_gone)
			break;

		if (g_reload) {
			g_reload = 0;
			log_info("SIGHUP: reloading blueprint/style/i18n");
			i18n_map_free(&in.i18n);
			i18n_map_init(&in.i18n);
			i18n_load_lang(&in.i18n, i18n_lang);
			/* Preview is the only session; surface 1 is its single window. */
			if (facade_broker_reload_surface(broker, 1, 1) != 0)
				log_warn("SIGHUP: reload_surface(s1/1) failed");
		}

		if (deadline_ms >= 0) {
			deadline_ms -= 50;
			if (deadline_ms <= 0) {
				log_info("timeout reached");
				break;
			}
		}
	}

	if (preview) {
		facade_bind_quit(preview);
		facade_bind_disconnect(preview);
	}
	/* Only SIGTERM logic if it is still alive — kill(-1)-style ESRCH is fine,
	 * but a blocking waitpid on an already-reaped pid would return immediately
	 * only if we still own the zombie; use WNOHANG then a short bounded wait. */
	if (logic_pid > 0 && kill(logic_pid, 0) == 0) {
		kill(logic_pid, SIGTERM);
		for (int i = 0; i < 50; i++) {
			if (waitpid(logic_pid, NULL, WNOHANG) == logic_pid)
				break;
			usleep(10000);
		}
	} else if (logic_pid > 0) {
		/* reap if still a zombie under us */
		waitpid(logic_pid, NULL, WNOHANG);
	}
	if (face_pid > 0 && kill(face_pid, 0) == 0) {
		kill(face_pid, SIGTERM);
		for (int i = 0; i < 50; i++) {
			if (waitpid(face_pid, NULL, WNOHANG) == face_pid)
				break;
			usleep(10000);
		}
	} else if (face_pid > 0) {
		waitpid(face_pid, NULL, WNOHANG);
	}

	facade_broker_stop(broker);
	facade_broker_free(broker);
	i18n_map_free(&in.i18n);

	if (report)
		log_info("report: see log output above (squiz logs to stderr)");

	sock_cleanup(face_sock, bind_sock);

	log_info("squiz exiting");
	log_close();
	return 0;
}
