/* cache.c */
/* Cache invalidation: checksum-based, disposable per-app cache */

#define _POSIX_C_SOURCE 200809L
#include "cache.h"
#include "../../log.h"
#include "../../sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Read entire file into malloc'd buffer. Returns NULL on failure. */
static char *cache_read_file(const char *path) {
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

/* Create parent directories recursively */
static void mkdir_p(const char *path) {
	char tmp[1024];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			mkdir(tmp, 0755);
			*p = '/';
		}
	}
	mkdir(tmp, 0755);
}

char *cache_get_or_regenerate(facade_store_t *s, const char *cache_dir,
                              const char *app_identity, const char *source_path,
                              const char *cache_type,
                              cache_regenerate_fn regenerate_cb, void *ud) {
	if (!s || !source_path || !regenerate_cb) return NULL;

	/* Compute source checksum */
	char *source_cs = sha256_file(source_path);
	if (!source_cs) return NULL;

	/* Check DB for existing cache entry */
	char cached_path[1024] = {0};
	char stored_cs[65] = {0};
	int found = store_cache_get(s, app_identity, source_path,
	                            cached_path, sizeof(cached_path),
	                            stored_cs, sizeof(stored_cs));

	/* If checksum matches, return cached data */
	if (found && stored_cs[0] && strcmp(stored_cs, source_cs) == 0) {
		char *cached = cache_read_file(cached_path);
		if (cached) {
			log_debug("CACHE: hit for %s (checksum match)", source_path);
			free(source_cs);
			return cached;
		}
		log_warn("CACHE: entry exists but file unreadable: %s", cached_path);
	}

	/* Read source and regenerate */
	char *source_text = cache_read_file(source_path);
	if (!source_text) { free(source_cs); return NULL; }

	char *result = regenerate_cb(source_text, ud);
	free(source_text);
	if (!result) { free(source_cs); return NULL; }

	/* Store in cache: {cache_dir}/{cs8}/{cs8}.{type} */
	if (cache_dir) {
		char cs8[9];
		snprintf(cs8, sizeof(cs8), "%s", source_cs);

		char cache_path[1024];
		snprintf(cache_path, sizeof(cache_path), "%s/%s/%s.%s",
		         cache_dir, cs8, cs8, cache_type);

		/* Create parent directory */
		char cache_file_dir[1024];
		char *slash = strrchr(cache_path, '/');
		if (slash) {
			size_t len = slash - cache_path;
			memcpy(cache_file_dir, cache_path, len);
			cache_file_dir[len] = '\0';
			mkdir_p(cache_file_dir);
		}

		FILE *f = fopen(cache_path, "w");
		if (f) {
			fputs(result, f);
			fclose(f);
			store_cache_put(s, app_identity, source_path, source_cs,
			                cache_path, cache_type);
			log_debug("CACHE: stored %s → %s", source_path, cache_path);
		} else {
			log_warn("CACHE: cannot write %s", cache_path);
		}
	}

	free(source_cs);
	return result;
}

int cache_clear(facade_store_t *s, const char *app_identity) {
	return store_cache_clear(s, app_identity);
}
