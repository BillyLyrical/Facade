/* cache_test.c */
/* Tests for cache invalidation: checksum-based store/get/clear */

#define _POSIX_C_SOURCE 200809L
#include "../../src/masqued/blueprint/cache.h"
#include "../../src/masqued/store/store.h"
#include "../../src/sha256.h"
#include "../../src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg) do { \
	tests_run++; \
	if (!(expr)) { \
		log_error("FAIL: %s (line %d)", msg, __LINE__); \
	} else { \
		tests_passed++; \
	} \
} while(0)

static const char *TEST_DB = "/home/masque/dev/Masque/tests/tmp/.masque/log/cache_test.db";
static const char *CACHE_DIR = "/home/masque/dev/Masque/tests/tmp/.masque/apps/test=abc12/cache";
static const char *SOURCE_DIR = "/home/masque/dev/Masque/tests/tmp/.masque/apps/test=abc12";

static char p[1024];

static void setup(void) {
	remove(TEST_DB);
	mkdir("/home/masque/dev/Masque/tests/tmp", 0755);
	mkdir("/home/masque/dev/Masque/tests/tmp/.masque", 0755);
	mkdir("/home/masque/dev/Masque/tests/tmp/.masque/log", 0755);
	mkdir("/home/masque/dev/Masque/tests/tmp/.masque/apps", 0755);
	mkdir(SOURCE_DIR, 0755);
	mkdir(CACHE_DIR, 0755);
}

static void write_file(const char *path, const char *content) {
	char dir[1024];
	snprintf(dir, sizeof(dir), "%s", path);
	char *slash = strrchr(dir, '/');
	if (slash) { *slash = '\0'; mkdir(dir, 0755); }
	FILE *f = fopen(path, "w");
	if (f) { fputs(content, f); fclose(f); }
}

/* Simple regenerate callback: just copies the source text */
static int regen_called = 0;
static char *simple_regenerate(const char *source_text, void *ud) {
	(void)ud;
	regen_called++;
	return strdup(source_text);
}

static void test_cache_miss_then_hit(void) {
	log_debug("test_cache_miss_then_hit...");
	setup();

	snprintf(p, sizeof(p), "%s/source.mkv", SOURCE_DIR);
	write_file(p, "bg = #FFFFFF\n");

	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");

	/* First call: cache miss, regen called */
	regen_called = 0;
	char *result = cache_get_or_regenerate(s, CACHE_DIR, "test=abc12",
	                                       p, "compiled_style",
	                                       simple_regenerate, NULL);
	ASSERT(result != NULL, "first call returns result");
	ASSERT(regen_called == 1, "regenerate called on miss");
	free(result);

	/* Second call: cache hit, regen NOT called */
	regen_called = 0;
	result = cache_get_or_regenerate(s, CACHE_DIR, "test=abc12",
	                                p, "compiled_style",
	                                simple_regenerate, NULL);
	ASSERT(result != NULL, "second call returns result");
	ASSERT(regen_called == 0, "regenerate NOT called on hit");
	free(result);

	store_close(s);
}

static void test_checksum_invalidation(void) {
	log_debug("test_checksum_invalidation...");
	setup();

	snprintf(p, sizeof(p), "%s/source.mkv", SOURCE_DIR);
	write_file(p, "bg = #FFFFFF\n");

	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");

	/* Prime cache */
	regen_called = 0;
	char *result = cache_get_or_regenerate(s, CACHE_DIR, "test=abc12",
	                                       p, "compiled_style",
	                                       simple_regenerate, NULL);
	ASSERT(result != NULL, "cache primed");
	ASSERT(regen_called == 1, "regen called");
	free(result);

	/* Modify source file — invalidates cache */
	write_file(p, "bg = #000000\n");

	/* Should detect mismatch, re-regenerate */
	regen_called = 0;
	result = cache_get_or_regenerate(s, CACHE_DIR, "test=abc12",
	                                p, "compiled_style",
	                                simple_regenerate, NULL);
	ASSERT(result != NULL, "returns result after invalidation");
	ASSERT(regen_called == 1, "regen called after file change");
	free(result);

	store_close(s);
}

static void test_cache_clear(void) {
	log_debug("test_cache_clear...");
	setup();

	snprintf(p, sizeof(p), "%s/source.mkv", SOURCE_DIR);
	write_file(p, "bg = #FFFFFF\n");

	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");

	/* Prime cache */
	cache_get_or_regenerate(s, CACHE_DIR, "test=abc12",
	                        p, "compiled_style",
	                        simple_regenerate, NULL);

	/* Verify cache entry exists */
	char cached_path[1024], stored_cs[65];
	int found = store_cache_get(s, "test=abc12", p,
	                            cached_path, sizeof(cached_path),
	                            stored_cs, sizeof(stored_cs));
	ASSERT(found == 1, "cache entry exists before clear");

	/* Clear cache */
	int rc = cache_clear(s, "test=abc12");
	ASSERT(rc == 0, "cache_clear succeeds");

	/* Verify entry removed */
	found = store_cache_get(s, "test=abc12", p,
	                       cached_path, sizeof(cached_path),
	                       stored_cs, sizeof(stored_cs));
	ASSERT(found == 0, "cache entry removed after clear");

	/* Verify cache file removed from disk */
	FILE *f = fopen(cached_path, "r");
	ASSERT(f == NULL, "cache file deleted from disk");
	if (f) fclose(f);

	/* Next call should re-generate */
	regen_called = 0;
	char *result = cache_get_or_regenerate(s, CACHE_DIR, "test=abc12",
	                                       p, "compiled_style",
	                                       simple_regenerate, NULL);
	ASSERT(result != NULL, "regenerates after clear");
	ASSERT(regen_called == 1, "regen called after clear");
	free(result);

	store_close(s);
}

static void test_cache_clear_all(void) {
	log_debug("test_cache_clear_all...");
	setup();

	/* Create two source files */
	snprintf(p, sizeof(p), "%s/a.mkv", SOURCE_DIR);
	write_file(p, "a = 1\n");
	char path_a[256];
	strncpy(path_a, p, sizeof(path_a));

	snprintf(p, sizeof(p), "%s/b.mkv", SOURCE_DIR);
	write_file(p, "b = 2\n");
	char path_b[256];
	strncpy(path_b, p, sizeof(path_b));

	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");

	/* Prime both */
	cache_get_or_regenerate(s, CACHE_DIR, "test=abc12", path_a,
	                        "compiled_style", simple_regenerate, NULL);
	cache_get_or_regenerate(s, CACHE_DIR, "test=abc12", path_b,
	                        "compiled_style", simple_regenerate, NULL);

	/* Clear all (NULL identity) */
	int rc = cache_clear(s, NULL);
	ASSERT(rc == 0, "cache_clear all succeeds");

	/* Both entries gone */
	char cached_path[1024], stored_cs[65];
	ASSERT(store_cache_get(s, "test=abc12", path_a, cached_path, sizeof(cached_path),
	       stored_cs, sizeof(stored_cs)) == 0, "entry A removed");
	ASSERT(store_cache_get(s, "test=abc12", path_b, cached_path, sizeof(cached_path),
	       stored_cs, sizeof(stored_cs)) == 0, "entry B removed");

	store_close(s);
}

int main(void) {
	log_info("=== cache_test ===");
	test_cache_miss_then_hit();
	test_checksum_invalidation();
	test_cache_clear();
	test_cache_clear_all();
	remove(TEST_DB);
	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
