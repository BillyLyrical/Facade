/* blueprint.c */
/* Blueprint resolution: identity → DB pin → filesystem fallback → inline text */

#define _POSIX_C_SOURCE 200809L
#include "blueprint.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>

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

	/* 2. DB pin — (app_identity, bp_name) → file path → read file */
	char bp_path[4096];
	if (store_blueprint_get(store, app_identity, bp_name,
	                        bp_path, sizeof(bp_path)) == 0) {
		char *text = read_file(bp_path);
		if (text) {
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
