/* store_test.c */
/* Tests for SQLite store */

#include "../../masque/src/masqued/store/store.h"
#include "../../masque/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static const char *TEST_DB = "tmp/.masque/log/store_test.db";

static void cleanup(void) { remove(TEST_DB); }

static void test_open_close(void) {
	log_debug("test_open_close...");
	system("mkdir -p tmp/.masque/log");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open succeeds");
	store_close(s);
}

static void test_blueprints(void) {
	log_debug("test_blueprints...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_blueprint_count(s) == 0, "initial count = 0");

	ASSERT(store_blueprint_add(s, "counter=abc12", "main", "/tmp/main.masque",
	       "deadbeef", NULL) == 0, "add blueprint");
	ASSERT(store_blueprint_count(s) == 1, "count = 1 after add");

	char path[256], checksum[65];
	ASSERT(store_blueprint_get(s, "counter=abc12", "main", path, sizeof(path),
	       checksum, sizeof(checksum)) == 1, "get blueprint");
	ASSERT(strcmp(path, "/tmp/main.masque") == 0, "correct path");
	ASSERT(strcmp(checksum, "deadbeef") == 0, "correct checksum");

	ASSERT(store_blueprint_remove(s, "counter=abc12", "main") == 0, "remove blueprint");
	ASSERT(store_blueprint_count(s) == 0, "count = 0 after remove");

	store_close(s);
}

static void test_facades(void) {
	log_debug("test_facades...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_facade_count(s) == 0, "initial count = 0");

	ASSERT(store_facade_add(s, "gtk", "/usr/bin/gtk-facade", "GTK", 1) == 0, "add facade");
	ASSERT(store_facade_count(s) == 1, "count = 1 after add");

	char id[64], path[256];
	ASSERT(store_facade_get_default(s, id, sizeof(id), path, sizeof(path)) == 1, "get default");
	ASSERT(strcmp(id, "gtk") == 0, "default id = gtk");

	ASSERT(store_facade_get(s, "gtk", path, sizeof(path)) == 1, "get facade");
	ASSERT(strcmp(path, "/usr/bin/gtk-facade") == 0, "correct path");

	ASSERT(store_facade_remove(s, "gtk") == 0, "remove facade");
	ASSERT(store_facade_count(s) == 0, "count = 0 after remove");

	store_close(s);
}

static void test_logic(void) {
	log_debug("test_logic...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_logic_register(s, "counter", "main", "/tmp/main.masque", "gtk", 1) == 0, "register logic");

	char bp[64], fac[64];
	ASSERT(store_logic_get(s, "counter", bp, sizeof(bp), fac, sizeof(fac)) == 1, "get logic");
	ASSERT(strcmp(bp, "main") == 0, "correct bp_name");
	ASSERT(strcmp(fac, "gtk") == 0, "correct facade_id");

	ASSERT(store_logic_remove(s, "counter") == 0, "remove logic");
	ASSERT(store_logic_get(s, "counter", bp, sizeof(bp), fac, sizeof(fac)) == 0, "get after remove = not found");

	store_close(s);
}

static void test_prefs(void) {
	log_debug("test_prefs...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_pref_set(s, "gtk", "language", "fr") == 0, "set pref");

	char val[64];
	ASSERT(store_pref_get(s, "gtk", "language", val, sizeof(val)) == 1, "get pref");
	ASSERT(strcmp(val, "fr") == 0, "correct value");

	store_close(s);
}

static void test_translations(void) {
	log_debug("test_translations...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_translation_add(s, "en", "fr", "Hello", "Bonjour") == 0, "add translation");

	char dst[64];
	ASSERT(store_translation_get(s, "en", "fr", "Hello", dst, sizeof(dst)) == 1, "get translation");
	ASSERT(strcmp(dst, "Bonjour") == 0, "correct translation");

	ASSERT(store_translation_get(s, "en", "fr", "Missing", dst, sizeof(dst)) == 0, "missing = not found");

	store_close(s);
}

static void test_i18n(void) {
	log_debug("test_i18n...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_i18n_add(s, "@cancel", "en", "Cancel") == 0, "add i18n");
	ASSERT(store_i18n_add(s, "@cancel", "fr", "Annuler") == 0, "add i18n fr");

	char out[64];
	ASSERT(store_i18n_get(s, "@cancel", "en", out, sizeof(out)) == 1, "get i18n en");
	ASSERT(strcmp(out, "Cancel") == 0, "correct en");

	ASSERT(store_i18n_get(s, "@cancel", "fr", out, sizeof(out)) == 1, "get i18n fr");
	ASSERT(strcmp(out, "Annuler") == 0, "correct fr");

	store_close(s);
}

static void test_config(void) {
	log_debug("test_config...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_config_set(s, "default_facade", "gtk") == 0, "set config");

	char val[64];
	ASSERT(store_config_get(s, "default_facade", val, sizeof(val)) == 1, "get config");
	ASSERT(strcmp(val, "gtk") == 0, "correct value");

	ASSERT(store_config_get(s, "nonexistent", val, sizeof(val)) == 0, "missing = not found");

	store_close(s);
}

static void test_recent(void) {
	log_debug("test_recent...");
	cleanup();
	masque_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	ASSERT(store_recent_add(s, "counter", "main", "gtk") == 0, "add recent");
	ASSERT(store_recent_add(s, "calculator", "calc", "qt") == 0, "add recent 2");

	char buf[1024];
	int len = store_recent_list(s, buf, sizeof(buf));
	ASSERT(len > 0, "recent list not empty");
	ASSERT(strstr(buf, "counter") != NULL, "recent contains counter");
	ASSERT(strstr(buf, "calculator") != NULL, "recent contains calculator");

	store_close(s);
}

int main(void) {
	log_init(NULL);
	log_info("=== store_test ===");
	test_open_close();
	test_blueprints();
	test_facades();
	test_logic();
	test_prefs();
	test_translations();
	test_i18n();
	test_config();
	test_recent();
	cleanup();
	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
