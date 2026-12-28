/* import.c */
/* Parse .i18n files (key=value format) and load into SQLite store */

#define _POSIX_C_SOURCE 200809L
#include "import.h"
#include "../../log.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define MAX_LINE 4096
#define MAX_KEY  256
#define MAX_VAL  2048

/* --- UTF-8 validation --- */

int i18n_validate_utf8(const char *buf, int len) {
	const unsigned char *s = (const unsigned char *)buf;
	int i = 0;
	while (i < len) {
		if (s[i] <= 0x7F) {
			i++;
		} else if ((s[i] & 0xE0) == 0xC0) {
			if (i + 1 >= len || (s[i+1] & 0xC0) != 0x80) return -1;
			i += 2;
		} else if ((s[i] & 0xF0) == 0xE0) {
			if (i + 2 >= len || (s[i+1] & 0xC0) != 0x80 || (s[i+2] & 0xC0) != 0x80) return -1;
			i += 3;
		} else if ((s[i] & 0xF8) == 0xF0) {
			if (i + 3 >= len || (s[i+1] & 0xC0) != 0x80 || (s[i+2] & 0xC0) != 0x80 || (s[i+3] & 0xC0) != 0x80) return -1;
			i += 4;
		} else {
			return -1;
		}
	}
	return 0;
}

/* --- Line parsing --- */

static char *trim(char *s) {
	while (*s && isspace((unsigned char)*s)) s++;
	char *end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1])) end--;
	*end = '\0';
	return s;
}

static int parse_line(const char *line, char *key_out, char *val_out, int *section) {
	/* Skip blank lines and comments */
	const char *p = line;
	while (*p && isspace((unsigned char)*p)) p++;
	if (*p == '\0' || *p == '#') return 0;

	/* Section headers [locale] [translations] */
	if (*p == '[') {
		if (strstr(p, "[locale]")) *section = 0;
		else if (strstr(p, "[translations]")) *section = 1;
		return 0;
	}

	/* Only parse translations section */
	if (*section != 1) return 0;

	/* Find += first (irregular plural), then = (plain) */
	const char *op = NULL;
	int is_plural = 0;

	const char *plus_eq = strstr(p, "+=");
	const char *eq = strchr(p, '=');

	if (plus_eq && (!eq || plus_eq < eq)) {
		op = plus_eq;
		is_plural = 1;
	} else if (eq) {
		op = eq;
		is_plural = 0;
	} else {
		return -1;  /* no = found */
	}

	/* Extract key (trim whitespace) */
	int klen = (int)(op - p);
	while (klen > 0 && isspace((unsigned char)p[klen - 1])) klen--;
	if (klen <= 0 || klen >= MAX_KEY) return -1;
	memcpy(key_out, p, klen);
	key_out[klen] = '\0';

	/* Skip operator */
	const char *val_start = op + (is_plural ? 2 : 1);

	/* Extract value (trim whitespace, strip trailing newline) */
	val_start = trim((char *)val_start);
	int vlen = (int)strlen(val_start);
	while (vlen > 0 && (val_start[vlen-1] == '\n' || val_start[vlen-1] == '\r')) vlen--;
	if (vlen <= 0 || vlen >= MAX_VAL) return -1;
	memcpy(val_out, val_start, vlen);
	val_out[vlen] = '\0';

	/* If plural (+=), append + to key for storage */
	if (is_plural) {
		int klen2 = klen;
		key_out[klen2] = '+';
		key_out[klen2 + 1] = '\0';
	}

	return 1;
}

/* --- Import --- */

int i18n_import_file(facade_store_t *store, const char *path,
                     const char *lang) {
	FILE *f = fopen(path, "rb");
	if (!f) {
		log_error("i18n_import: cannot open %s", path);
		return -1;
	}

	/* Read entire file for UTF-8 validation */
	fseek(f, 0, SEEK_END);
	long flen = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = malloc(flen + 1);
	if (!buf) { fclose(f); return -1; }
	fread(buf, 1, flen, f);
	buf[flen] = '\0';
	fclose(f);

	/* Validate UTF-8 */
	if (i18n_validate_utf8(buf, (int)flen) != 0) {
		log_error("i18n_import: invalid UTF-8 in %s", path);
		free(buf);
		return -1;
	}

	/* Parse line by line */
	int count = 0;
	int section = -1;  /* -1 = before any section, 0 = locale, 1 = translations */
	char key[MAX_KEY];
	char val[MAX_VAL];
	char *line = buf;
	char *nl;

	while (line && *line) {
		nl = strchr(line, '\n');
		if (nl) *nl = '\0';

		int rc = parse_line(line, key, val, &section);
		if (rc == 1) {
			if (store_i18n_add(store, key, lang, val) == 0)
				count++;
			else
				log_warn("i18n_import: failed to store %s = %s", key, val);
		} else if (rc == -1) {
			log_warn("i18n_import: malformed line: %s", line);
		}

		line = nl ? nl + 1 : NULL;
	}

	free(buf);
	log_info("i18n_import: imported %d entries from %s", count, path);
	return count;
}

/* --- Language from filename --- */

char *i18n_lang_from_filename(const char *path, char *out, size_t out_sz) {
	if (!out || out_sz == 0) return out;
	out[0] = '\0';
	if (!path) return out;
	const char *base = strrchr(path, '/');
	base = base ? base + 1 : path;
	snprintf(out, out_sz, "%s", base);
	char *ext = strstr(out, ".i18n");
	if (ext) *ext = '\0';
	return out;
}

/* --- Import (scoped) --- */

static int ends_with_i18n(const char *name) {
	const char *ext = strrchr(name, '.');
	return ext && strcmp(ext, ".i18n") == 0;
}

int i18n_import_file_scoped(facade_store_t *store, const char *path,
                            const char *lang,
                            const char *app_identity, int override_level) {
	char lang_buf[128];
	if (!lang || !lang[0])
		lang = i18n_lang_from_filename(path, lang_buf, sizeof(lang_buf));

	FILE *f = fopen(path, "rb");
	if (!f) {
		log_error("i18n_import_scoped: cannot open %s", path);
		return -1;
	}

	fseek(f, 0, SEEK_END);
	long flen = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = malloc(flen + 1);
	if (!buf) { fclose(f); return -1; }
	fread(buf, 1, flen, f);
	buf[flen] = '\0';
	fclose(f);

	if (i18n_validate_utf8(buf, (int)flen) != 0) {
		log_error("i18n_import_scoped: invalid UTF-8 in %s", path);
		free(buf);
		return -1;
	}

	int count = 0;
	int section = -1;
	char key[MAX_KEY];
	char val[MAX_VAL];
	char *line = buf;
	char *nl;

	while (line && *line) {
		nl = strchr(line, '\n');
		if (nl) *nl = '\0';

		int rc = parse_line(line, key, val, &section);
		if (rc == 1) {
			if (store_i18n_add_scoped(store, key, lang, val,
			                          app_identity, override_level) == 0)
				count++;
			else
				log_warn("i18n_import_scoped: failed to store %s = %s", key, val);
		} else if (rc == -1) {
			log_warn("i18n_import_scoped: malformed line: %s", line);
		}

		line = nl ? nl + 1 : NULL;
	}

	free(buf);
	log_info("i18n_import_scoped: imported %d entries from %s (identity=%s, level=%d)",
	         count, path, app_identity ? app_identity : "global", override_level);
	return count;
}

/* --- Import directory --- */

/* Not language packs: app.i18n (lang would be "app") and my_very_own
 * (user patches — imported separately under the active target language). */
static int is_non_language_pack(const char *name) {
	return strcmp(name, "app.i18n") == 0 ||
	       strcmp(name, "my_very_own.i18n") == 0;
}

int i18n_import_dir(facade_store_t *store, const char *dir,
                    const char *app_identity, int override_level) {
	DIR *d = opendir(dir);
	if (!d) return -1;

	int total = 0;
	struct dirent *ent;
	char path[1024];

	while ((ent = readdir(d)) != NULL) {
		if (!ends_with_i18n(ent->d_name)) continue;
		if (is_non_language_pack(ent->d_name)) continue;
		snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
		char lang[128];
		i18n_lang_from_filename(path, lang, sizeof(lang));
		int n = i18n_import_file_scoped(store, path, lang,
		                               app_identity, override_level);
		if (n > 0) total += n;
	}

	closedir(d);
	log_info("i18n_import_dir: imported %d entries from %s", total, dir);
	return total;
}

/* --- Import zip --- */

/* Run argv and wait. No shell: paths are data, never command syntax.
 * Tricky: CodeQL flagged the old system("unzip '...'") form as command
 * injection — single quotes do not survive a quote in the path. */
static int run_wait(char *const argv[]) {
	posix_spawn_file_actions_t fa;
	if (posix_spawn_file_actions_init(&fa) != 0) return -1;
	int nullfd = open("/dev/null", O_WRONLY);
	if (nullfd >= 0) {
		posix_spawn_file_actions_adddup2(&fa, nullfd, 1);
		posix_spawn_file_actions_adddup2(&fa, nullfd, 2);
	}
	pid_t pid = 0;
	int rc = posix_spawnp(&pid, argv[0], &fa, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	if (nullfd >= 0) close(nullfd);
	if (rc != 0) return -1;
	int st;
	if (waitpid(pid, &st, 0) < 0) return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* Recursive delete of our own mkdtemp scratch only — never a user path. */
static void remove_tree(const char *path) {
	DIR *d = opendir(path);
	if (d) {
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL) {
			if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
				continue;
			char child[1024];
			if (snprintf(child, sizeof(child), "%s/%s", path, ent->d_name) >= (int)sizeof(child))
				continue;
			struct stat st;
			if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode))
				remove_tree(child);
			else
				unlink(child);
		}
		closedir(d);
	}
	rmdir(path);
}

/* Scratch home: $FACADE_HOME/i18n/.extract-XXXXXX
 * (P1 spirit for non-socket scratch — never /tmp; mkdtemp subdirectory
 *  so we never clobber real .i18n files sitting in i18n/). */
static int i18n_extract_dir(char *tmpl, size_t cap) {
	const char *home = getenv("FACADE_HOME");
	if (!home || !*home) {
		const char *h = getenv("HOME");
		static char buf[512];
		snprintf(buf, sizeof(buf), "%s/.facade", h ? h : "/tmp");
		home = buf;
	}
	char dir[768];
	int n = snprintf(dir, sizeof(dir), "%s/i18n", home);
	if (n < 0 || (size_t)n >= sizeof(dir))
		return -1;
	if (mkdir(dir, 0700) != 0 && errno != EEXIST)
		return -1;
	/* Hidden prefix — not a .i18n file, not confused with user packs. */
	if (snprintf(tmpl, cap, "%s/.extract-XXXXXX", dir) >= (int)cap)
		return -1;
	return mkdtemp(tmpl) ? 0 : -1;
}

int i18n_import_zip(facade_store_t *store, const char *zip_path,
                    const char *app_identity, int override_level) {
	char tmpdir[512];
	if (i18n_extract_dir(tmpdir, sizeof tmpdir) != 0) {
		log_error("i18n_import_zip: cannot create extract dir under i18n/");
		return -1;
	}

	char *unzip_argv[] = {
		"unzip", "-o", (char *)zip_path, "-d", tmpdir, NULL
	};
	if (run_wait(unzip_argv) != 0) {
		log_error("i18n_import_zip: unzip failed for %s", zip_path);
		remove_tree(tmpdir);
		return -1;
	}

	int total = i18n_import_dir(store, tmpdir, app_identity, override_level);

	/* Tidy-up: extract is soon-to-be-deleted scratch — remove it. */
	remove_tree(tmpdir);

	return total;
}

/* --- Read [about] metadata --- */

int i18n_read_about(const char *path, char *title, int title_cap,
                    char *desc, int desc_cap) {
	title[0] = '\0';
	desc[0] = '\0';

	FILE *f = fopen(path, "rb");
	if (!f) return -1;

	char line[MAX_LINE];
	int in_about = 0;

	while (fgets(line, sizeof(line), f)) {
		char *p = line;
		while (*p && isspace((unsigned char)*p)) p++;
		if (*p == '\0' || *p == '#') continue;

		if (*p == '[') {
			if (strstr(p, "[about]")) { in_about = 1; continue; }
			if (*p == '[' && in_about) break;
		}

		if (!in_about) continue;

		char *eq = strchr(p, '=');
		if (!eq) continue;

		int klen = (int)(eq - p);
		while (klen > 0 && isspace((unsigned char)p[klen - 1])) klen--;

		const char *val = eq + 1;
		while (*val && isspace((unsigned char)*val)) val++;
		int vlen = (int)strlen(val);
		while (vlen > 0 && (val[vlen-1] == '\n' || val[vlen-1] == '\r' || isspace((unsigned char)val[vlen-1]))) vlen--;

		if (klen == 5 && memcmp(p, "title", 5) == 0) {
			int c = vlen < title_cap - 1 ? vlen : title_cap - 1;
			memcpy(title, val, c);
			title[c] = '\0';
		} else if (klen == 11 && memcmp(p, "description", 11) == 0) {
			int c = vlen < desc_cap - 1 ? vlen : desc_cap - 1;
			memcpy(desc, val, c);
			desc[c] = '\0';
		}
	}

	fclose(f);
	return (title[0] || desc[0]) ? 0 : -1;
}

/* --- Export --- */

struct export_ctx {
	FILE *f;
	int count;
};

static void export_i18n_cb(const char *symbol, const char *output, void *ud) {
	struct export_ctx *ctx = ud;
	int slen = (int)strlen(symbol);
	if (slen > 0 && symbol[slen - 1] == '+') {
		/* Stored key+ → file form: key += value */
		fprintf(ctx->f, "%.*s += %s\n", slen - 1, symbol, output);
	} else {
		fprintf(ctx->f, "%s = %s\n", symbol, output);
	}
	ctx->count++;
}

int i18n_export_file(facade_store_t *store, const char *path,
                     const char *lang) {
	if (!store || !path || !lang || !lang[0]) {
		log_error("i18n_export: missing store/path/lang");
		return -1;
	}

	FILE *f = fopen(path, "wb");
	if (!f) {
		log_error("i18n_export: cannot open %s", path);
		return -1;
	}

	/* Header + minimal [locale]/[about]. Locale formatting rules are not
	 * stored in the DB yet (import skips [locale]); reimport only needs
	 * [translations]. Title/description can be filled by hand. */
	fprintf(f, "# %s.i18n — exported from Facade DB\n", lang);
	fprintf(f, "\n[locale]\n[about]\n");
	fprintf(f, "title = %s\n", lang);
	fprintf(f, "description = Exported from Facade DB\n");
	fprintf(f, "\n[translations]\n\n");

	struct export_ctx ctx = { .f = f, .count = 0 };
	store_i18n_foreach_lang(store, lang, NULL, export_i18n_cb, &ctx);
	fclose(f);

	if (ctx.count == 0) {
		log_warn("i18n_export: no entries for lang '%s' → %s", lang, path);
		unlink(path);
		return 0;
	}

	log_info("i18n_export: wrote %d entries to %s", ctx.count, path);
	return ctx.count;
}
