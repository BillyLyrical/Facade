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
#include <stdint.h>
#include <dirent.h>
#include <unistd.h>
#include <ctype.h>

/* --- Filesystem helpers --- */

static char *bp_dir_for_app(const char *blueprint_dir, const char *identity) {
	if (!blueprint_dir || !identity) return NULL;

	/* Flat layout: {blueprint_dir}/{name}/ — files identified by extension */
	char path[1024];
	snprintf(path, sizeof(path), "%s/%s", blueprint_dir, identity);
	DIR *d = opendir(path);
	if (d) { closedir(d); return strdup(path); }

	/* Fall back to scanning for {name}=* directories (legacy) */
	d = opendir(blueprint_dir);
	if (!d) return NULL;

	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		if (strncmp(ent->d_name, identity, strlen(identity)) != 0) continue;
		if (ent->d_name[strlen(identity)] != '=') continue;
		snprintf(path, sizeof(path), "%s/%s", blueprint_dir, ent->d_name);
		DIR *bd = opendir(path);
		if (bd) {
			closedir(bd);
			closedir(d);
			return strdup(path);
		}
	}
	closedir(d);
	return NULL;
}

/* Find the latest blueprint file matching {bp_name}=*.face in dir.
 * Lexicographic sort, last wins (matches `ls` default order).
 * readdir order is filesystem-dependent — must strcmp, not "last seen". */
static char *find_latest_bp(const char *dir, const char *bp_name) {
	DIR *d = opendir(dir);
	if (!d) return NULL;

	char prefix[256];
	snprintf(prefix, sizeof(prefix), "%s=", bp_name);

	char latest[1024] = {0};
	char latest_name[256] = {0};
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		const char *name = ent->d_name;
		/* Must start with {bp_name}= and end with .face */
		if (strncmp(name, prefix, strlen(prefix)) != 0) continue;
		const char *ext = strrchr(name, '.');
		if (!ext || strcmp(ext, ".face") != 0) continue;
		/* Lexicographic: keep the greatest name */
		if (!latest_name[0] || strcmp(name, latest_name) > 0) {
			snprintf(latest_name, sizeof(latest_name), "%s", name);
			snprintf(latest, sizeof(latest), "%s/%s", dir, name);
		}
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

char *bp_resolve(facade_store_t *store, const char *blueprint_dir,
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

	/* 3. Filesystem scan — {blueprint_dir}/{identity}/{bp_name}=*.face */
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

const char *bp_pref_get(const char *blueprint_dir, const char *app_name,
                        const char *app_identity,
                        facade_store_t *store, const char *face_id,
                        const char *key) {
	g_pref_buf[0] = '\0';

	/* 1. Per-app config file (highest priority). Apps write under the
	 * name they know ("demonstrator"); native bins under name=hash. */
	if (blueprint_dir && key) {
		const char *cfg_keys[2];
		int ncfg = 0;
		if (app_name && app_name[0]) cfg_keys[ncfg++] = app_name;
		if (app_identity && app_identity[0] &&
		    (!app_name || strcmp(app_name, app_identity) != 0))
			cfg_keys[ncfg++] = app_identity;
		for (int i = 0; i < ncfg; i++) {
			bp_app_config_t *cfg = bp_read_app_config(blueprint_dir, cfg_keys[i]);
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
	}

	/* 2. DB user_prefs. store_pref_get returns 1=found (NOT 0-on-success).
	 * app_name first (what CMD_SET_LANGUAGE writes), then hashed
	 * identity (native apps), then face_id (older/global path). */
	if (store && key) {
		const char *pref_keys[3];
		int npref = 0;
		if (app_name && app_name[0]) pref_keys[npref++] = app_name;
		if (app_identity && app_identity[0] &&
		    (!app_name || strcmp(app_name, app_identity) != 0))
			pref_keys[npref++] = app_identity;
		if (face_id && face_id[0] &&
		    (!app_name || strcmp(app_name, face_id) != 0) &&
		    (!app_identity || strcmp(app_identity, face_id) != 0))
			pref_keys[npref++] = face_id;
		for (int i = 0; i < npref; i++) {
			if (store_pref_get(store, pref_keys[i], key,
			                   g_pref_buf, sizeof(g_pref_buf)) > 0 &&
			    g_pref_buf[0]) {
				log_debug("BLUEPRINT: pref '%s'='%s' from DB ('%s')",
				          key, g_pref_buf, pref_keys[i]);
				return g_pref_buf;
			}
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
	if (strcmp(ext, ".mkv") == 0) return STYLE_DIALECT_FACADE_KV;
	return STYLE_DIALECT_NONE;
}

static int dialect_in_list(uint8_t dialect, const uint8_t *list, uint8_t count) {
	for (uint8_t i = 0; i < count; i++) {
		if (list[i] == dialect) return 1;
	}
	return 0;
}

char *bp_resolve_stylesheet(facade_store_t *store, const char *app_identity,
                            const char *face_type,
                            const uint8_t *face_dialects, uint8_t dialect_count,
                            const char *global_style,
                            uint8_t *dialect_out,
                            char *path_out, size_t path_cap) {
	if (dialect_out) *dialect_out = STYLE_DIALECT_NONE;
	if (path_out && path_cap) path_out[0] = '\0';

	/* 1. Check style_prefs DB (app-specific, then global)
	 * store_style_get: 1=found, 0=miss (same as store_face_get). */
	char path[1024] = {0};
	if (store && face_type) {
		if (store_style_get(store, face_type, app_identity, path,
		                    sizeof(path)) && path[0]) {
			uint8_t dialect = dialect_from_ext(path);
			if (dialect_count == 0 || dialect_in_list(dialect, face_dialects, dialect_count)) {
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
							if (path_out && path_cap) {
								strncpy(path_out, path, path_cap - 1);
								path_out[path_cap - 1] = '\0';
							}
							log_debug("BLUEPRINT: stylesheet from DB: %s (dialect=%d)", path, dialect);
							return text;
						}
					}
					fclose(f);
				}
			}
			log_debug("BLUEPRINT: DB stylesheet dialect %d not in face priority list", dialect);
		}
	}

	/* 2. Fall back to global facade-kv style (config text, not a file) */
	if (global_style && global_style[0]) {
		if (dialect_count == 0 || dialect_in_list(STYLE_DIALECT_FACADE_KV, face_dialects, dialect_count)) {
			if (dialect_out) *dialect_out = STYLE_DIALECT_FACADE_KV;
			return strdup(global_style);
		}
	}

	return NULL;
}
