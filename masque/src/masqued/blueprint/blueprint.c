/* blueprint.c */
/* Blueprint resolution: identity → DB pin → filesystem fallback → inline text */

#define _POSIX_C_SOURCE 200809L
#include "blueprint.h"
#include "../../log.h"
#include "../../sha256.h"
#include "../../com/wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>
#include <ctype.h>

/* --- Identity computation --- */

/* FNV-1a hash — fast, good distribution for collision avoidance */
static uint64_t fnv1a(const char *data, size_t len) {
	uint64_t hash = 14695981039346656037ULL;
	for (size_t i = 0; i < len; i++) {
		hash ^= (uint8_t)data[i];
		hash *= 1099511628211ULL;
	}
	return hash;
}

char *bp_compute_identity(const char *app_name, int app_pid) {
	if (!app_name || app_pid <= 0) return NULL;

	/* Read /proc/{pid}/exe to get the full path */
	char exe_path[1024];
	snprintf(exe_path, sizeof(exe_path), "/proc/%d/exe", app_pid);

	char real_path[1024];
	ssize_t n = readlink(exe_path, real_path, sizeof(real_path) - 1);
	if (n < 0) {
		log_warn("BLUEPRINT: cannot read /proc/%d/exe", app_pid);
	return NULL;
}
	real_path[n] = '\0';

	/* Hash the path and format as "name=hash[0:8]" */
	uint64_t hash = fnv1a(real_path, strlen(real_path));

	char *identity = malloc(strlen(app_name) + 7);
	if (!identity) return NULL;
	sprintf(identity, "%s=%05x", app_name, (unsigned)(hash & 0xFFFFF));
	log_debug("BLUEPRINT: identity for '%s' (pid %d) = '%s' (path=%s)",
	          app_name, app_pid, identity, real_path);
	return identity;
}

/* --- Filesystem helpers --- */

static char *bp_dir_for_app(const char *blueprint_dir, const char *identity) {
	if (!blueprint_dir || !identity) return NULL;
	char path[1024];
	snprintf(path, sizeof(path), "%s/%s/blueprints", blueprint_dir, identity);
	DIR *d = opendir(path);
	if (!d) return NULL;
	closedir(d);
	return strdup(path);
}

/* Find the latest blueprint file matching {bp_name}=*.masque in dir.
 * Lexicographic sort, last wins (matches `ls` default order). */
static char *find_latest_bp(const char *dir, const char *bp_name) {
	DIR *d = opendir(dir);
	if (!d) return NULL;

	char prefix[256];
	snprintf(prefix, sizeof(prefix), "%s=", bp_name);

	char latest[1024] = {0};
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		const char *name = ent->d_name;
		/* Must start with {bp_name}= and end with .masque */
		if (strncmp(name, prefix, strlen(prefix)) != 0) continue;
		const char *ext = strrchr(name, '.');
		if (!ext || strcmp(ext, ".masque") != 0) continue;
		/* Lexicographic: last wins */
		snprintf(latest, sizeof(latest), "%s/%s", dir, name);
	}
	closedir(d);
	return latest[0] ? strdup(latest) : NULL;
}

/* Read entire file into malloc'd buffer. Returns NULL on failure. */
static char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long fsize = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fsize <= 0) { fclose(f); return NULL; }
	char *buf = malloc(fsize + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, fsize, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

/* --- Blueprint resolution pipeline --- */

char *bp_resolve(masque_store_t *store, const char *blueprint_dir,
                 const char *app_identity, const char *bp_name,
                 const char *bp_inline) {
	/* 1. Inline text from app */
	if (bp_inline && bp_inline[0]) {
		log_debug("BLUEPRINT: using inline text from app");
		return strdup(bp_inline);
	}

	if (!bp_name || !app_identity) return NULL;

	/* 2. DB pin — (app_identity, bp_name) → file path → read file, verify checksum */
	char bp_path[4096];
	char bp_checksum[65] = {0};
	if (store_blueprint_get(store, app_identity, bp_name,
	                        bp_path, sizeof(bp_path),
	                        bp_checksum, sizeof(bp_checksum)) != 0) {
		char *text = read_file(bp_path);
		if (text) {
			/* Verify checksum — re-read and update if file changed on disk */
			if (bp_checksum[0]) {
				char *disk_cs = sha256_hex(text, strlen(text));
				if (disk_cs && strcmp(disk_cs, bp_checksum) != 0) {
					log_warn("BLUEPRINT: checksum mismatch for '%s': DB=%s disk=%s, updating",
					         bp_name, bp_checksum, disk_cs);
					store_blueprint_add(store, app_identity, bp_name,
					                    bp_path, disk_cs, NULL);
				}
				free(disk_cs);
			}
			log_debug("BLUEPRINT: resolved '%s' from DB pin: %s", bp_name, bp_path);
			return text;
		}
		log_warn("BLUEPRINT: DB pinned file not readable: %s", bp_path);
	}

	/* 3. Filesystem scan — {blueprint_dir}/{identity}/{bp_name}=*.masque */
	if (blueprint_dir) {
		char *app_dir = bp_dir_for_app(blueprint_dir, app_identity);
		if (app_dir) {
			char *fs_path = find_latest_bp(app_dir, bp_name);
			if (fs_path) {
				char *text = read_file(fs_path);
				if (text) {
					log_debug("BLUEPRINT: resolved '%s' from filesystem: %s", bp_name, fs_path);
					free(fs_path);
					free(app_dir);
					return text;
				}
				free(fs_path);
			}
			free(app_dir);
		}
	}

	return NULL;
}

/* --- Per-app facade lookup --- */

char *bp_app_facade(masque_store_t *store, const char *app_name) {
	if (!store || !app_name) return NULL;
	char facade[128] = {0};
	if (store_logic_get(store, app_name, NULL, 0, facade, sizeof(facade)) == 0
	    && facade[0]) {
		log_debug("BLUEPRINT: per-app facade for '%s' is '%s'", app_name, facade);
		return strdup(facade);
	}
	return NULL;
}

/* --- Per-app config --- */

static char *cfg_trim(char *s) {
	while (*s && isspace((unsigned char)*s)) s++;
	char *end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1])) end--;
	*end = '\0';
	return s;
}

bp_app_config_t *bp_read_app_config(const char *blueprint_dir,
                                    const char *app_identity) {
	if (!blueprint_dir || !app_identity) return NULL;

	char path[1024];
	snprintf(path, sizeof(path), "%s/%s/config", blueprint_dir, app_identity);

	FILE *f = fopen(path, "r");
	if (!f) return NULL;

	bp_app_config_t *cfg = calloc(1, sizeof(*cfg));
	if (!cfg) { fclose(f); return NULL; }

	int cap = 16;
	cfg->entries = malloc(cap * sizeof(bp_config_entry_t));
	if (!cfg->entries) { fclose(f); free(cfg); return NULL; }

	char line[1024];
	int in_prefs = 0;

	while (fgets(line, sizeof(line), f)) {
		char *s = cfg_trim(line);
		if (*s == '\0' || *s == '#') continue;

		if (*s == '[') {
			char *end = strchr(s, ']');
			if (end) {
				*end = '\0';
				in_prefs = (strcmp(s + 1, "prefs") == 0);
			}
			continue;
		}

		if (!in_prefs) continue;

		char *eq = strchr(s, '=');
		if (!eq) continue;

		*eq = '\0';
		char *key = cfg_trim(s);
		char *val = cfg_trim(eq + 1);

		if (cfg->count >= cap) {
			cap *= 2;
			cfg->entries = realloc(cfg->entries, cap * sizeof(bp_config_entry_t));
		}

		cfg->entries[cfg->count].key = strdup(key);
		cfg->entries[cfg->count].val = strdup(val);
		cfg->count++;
	}

	fclose(f);
	log_debug("BLUEPRINT: loaded %d prefs from %s", cfg->count, path);
	return cfg;
}

void bp_app_config_free(bp_app_config_t *cfg) {
	if (!cfg) return;
	for (int i = 0; i < cfg->count; i++) {
		free(cfg->entries[i].key);
		free(cfg->entries[i].val);
	}
	free(cfg->entries);
	free(cfg);
}

const char *bp_app_config_get(const bp_app_config_t *cfg, const char *key) {
	if (!cfg || !key) return NULL;
	for (int i = 0; i < cfg->count; i++) {
		if (strcmp(cfg->entries[i].key, key) == 0)
			return cfg->entries[i].val;
	}
	return NULL;
}

/* --- Per-app pref resolution --- */

/* Static buffer for returned value — valid until next bp_pref_get call */
static char g_pref_buf[1024];

const char *bp_pref_get(const char *blueprint_dir, const char *app_identity,
                        masque_store_t *store, const char *facade_id,
                        const char *key) {
	g_pref_buf[0] = '\0';

	/* 1. Per-app config file (highest priority) */
	if (blueprint_dir && app_identity && key) {
		bp_app_config_t *cfg = bp_read_app_config(blueprint_dir, app_identity);
		if (cfg) {
			const char *val = bp_app_config_get(cfg, key);
			if (val) {
				strncpy(g_pref_buf, val, sizeof(g_pref_buf) - 1);
				bp_app_config_free(cfg);
				log_debug("BLUEPRINT: pref '%s'='%s' from per-app config", key, g_pref_buf);
				return g_pref_buf;
			}
			bp_app_config_free(cfg);
		}
	}

	/* 2. DB user_prefs table */
	if (store && facade_id && key) {
		if (store_pref_get(store, facade_id, key, g_pref_buf, sizeof(g_pref_buf)) == 0
		    && g_pref_buf[0]) {
			log_debug("BLUEPRINT: pref '%s'='%s' from DB", key, g_pref_buf);
			return g_pref_buf;
		}
	}

	return NULL;
}

/* --- Stylesheet resolution --- */

static uint8_t dialect_from_ext(const char *path) {
	const char *ext = strrchr(path, '.');
	if (!ext) return STYLE_DIALECT_NONE;
	if (strcmp(ext, ".css") == 0) return STYLE_DIALECT_CSS;
	if (strcmp(ext, ".qss") == 0) return STYLE_DIALECT_QSS;
	if (strcmp(ext, ".mkv") == 0) return STYLE_DIALECT_MASQUE_KV;
	return STYLE_DIALECT_NONE;
}

static int dialect_in_list(uint8_t dialect, const uint8_t *list, uint8_t count) {
	for (uint8_t i = 0; i < count; i++) {
		if (list[i] == dialect) return 1;
	}
	return 0;
}

char *bp_resolve_stylesheet(masque_store_t *store, const char *app_identity,
                            const char *facade_type,
                            const uint8_t *facade_dialects, uint8_t dialect_count,
                            const char *global_style,
                            uint8_t *dialect_out) {
	if (dialect_out) *dialect_out = STYLE_DIALECT_NONE;

	/* 1. Check style_prefs DB (app-specific, then global) */
	char path[1024] = {0};
	if (store && facade_type) {
		if (store_style_get(store, facade_type, app_identity, path, sizeof(path)) == 0 && path[0]) {
			uint8_t dialect = dialect_from_ext(path);
			if (dialect_count == 0 || dialect_in_list(dialect, facade_dialects, dialect_count)) {
				FILE *f = fopen(path, "r");
				if (f) {
					fseek(f, 0, SEEK_END);
					long fsize = ftell(f);
					fseek(f, 0, SEEK_SET);
					if (fsize > 0) {
						char *text = malloc(fsize + 1);
						if (text) {
							size_t n = fread(text, 1, fsize, f);
							text[n] = '\0';
							fclose(f);
							if (dialect_out) *dialect_out = dialect;
							log_debug("BLUEPRINT: stylesheet from DB: %s (dialect=%d)", path, dialect);
							return text;
						}
					}
					fclose(f);
				}
			}
			log_debug("BLUEPRINT: DB stylesheet dialect %d not in facade priority list", dialect);
		}
	}

	/* 2. Fall back to global masque-kv style */
	if (global_style && global_style[0]) {
		if (dialect_count == 0 || dialect_in_list(STYLE_DIALECT_MASQUE_KV, facade_dialects, dialect_count)) {
			if (dialect_out) *dialect_out = STYLE_DIALECT_MASQUE_KV;
			return strdup(global_style);
		}
	}

	return NULL;
}
