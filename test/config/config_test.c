/* config_test.c */
/* Tests for config parser */

#include "config.h"
#include "log.h"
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

static void test_defaults(void) {
	log_debug("test_defaults...");
	facade_config_t *cfg = config_load("/nonexistent/file");
	ASSERT(cfg != NULL, "config_load returns defaults on missing file");
	if (!cfg) return;

	ASSERT(cfg->listen_uri != NULL, "listen_uri has default");
	ASSERT(cfg->db_path != NULL, "db_path has default");
	ASSERT(cfg->blueprint_dir != NULL, "blueprint_dir has default");
	ASSERT(cfg->admin_list != NULL, "admin_list has default");
	ASSERT(cfg->login == NULL, "login is NULL by default");
	ASSERT(cfg->password == NULL, "password is NULL by default");

	config_free(cfg);
}

static void test_parse(void) {
	log_debug("test_parse...");
	mkdir("../.face", 0755);
	const char *path = "tmp/facade_test_config.ini";
	FILE *f = fopen(path, "w");
	ASSERT(f != NULL, "create temp config file");
	if (!f) return;

	fprintf(f,
		"# comment\n"
		"[broker]\n"
		"listen = unix:///tmp/test.sock\n"
		"db_path = /tmp/test.db\n"
		"blueprint_dir = /tmp/bp\n"
		"\n"
		"[auth]\n"
		"login = admin\n"
		"password = secret123\n"
		"\n"
		"[prefs]\n"
		"admin = chieftan,groucho\n"
	);
	fclose(f);

	facade_config_t *cfg = config_load(path);
	ASSERT(cfg != NULL, "config_load parses file");
	if (!cfg) { remove(path); return; }

	ASSERT(strcmp(cfg->listen_uri, "unix:///tmp/test.sock") == 0, "listen_uri parsed");
	ASSERT(strcmp(cfg->db_path, "/tmp/test.db") == 0, "db_path parsed");
	ASSERT(strcmp(cfg->blueprint_dir, "/tmp/bp") == 0, "blueprint_dir parsed");
	ASSERT(strcmp(cfg->login, "admin") == 0, "login parsed");
	ASSERT(strcmp(cfg->password, "secret123") == 0, "password parsed");
	ASSERT(strcmp(cfg->admin_list, "chieftan,groucho") == 0, "admin_list parsed");

	config_free(cfg);
	remove(path);
}

static void test_config_get(void) {
	log_debug("test_config_get...");
	const char *path = "tmp/facade_test_config2.ini";
	FILE *f = fopen(path, "w");
	ASSERT(f != NULL, "create temp config file");
	if (!f) return;
	fprintf(f, "[broker]\nlisten = unix:///tmp/x.sock\n");
	fclose(f);

	facade_config_t *cfg = config_load(path);
	ASSERT(cfg != NULL, "load config");
	if (!cfg) { remove(path); return; }

	const char *v = config_get(cfg, "broker", "listen");
	ASSERT(v != NULL, "config_get finds key");
	ASSERT(strcmp(v, "unix:///tmp/x.sock") == 0, "config_get returns correct value");

	ASSERT(config_get(cfg, "broker", "nonexistent") == NULL, "config_get returns NULL for missing key");
	ASSERT(config_get(cfg, "nosuch", "listen") == NULL, "config_get returns NULL for missing section");

	config_free(cfg);
	remove(path);
}

static void test_admin_allowed(void) {
	log_debug("test_admin_allowed...");
	const char *path = "tmp/facade_test_config3.ini";
	FILE *f = fopen(path, "w");
	ASSERT(f != NULL, "create temp config file");
	if (!f) return;
	fprintf(f, "[prefs]\nadmin = chieftan,groucho\n");
	fclose(f);

	facade_config_t *cfg = config_load(path);
	ASSERT(cfg != NULL, "load config");
	if (!cfg) { remove(path); return; }

	ASSERT(config_admin_allowed(cfg, "chieftan") == 1, "chieftan allowed");
	ASSERT(config_admin_allowed(cfg, "groucho") == 1, "groucho allowed");
	ASSERT(config_admin_allowed(cfg, "malicious") == 0, "malicious denied");
	ASSERT(config_admin_allowed(cfg, NULL) == 0, "NULL denied");
	ASSERT(config_admin_allowed(NULL, "chieftan") == 0, "NULL cfg denied");

	config_free(cfg);
	remove(path);
}

static void test_admin_empty(void) {
	log_debug("test_admin_empty...");
	facade_config_t *cfg = config_load("/nonexistent");
	ASSERT(cfg != NULL, "load defaults");
	if (!cfg) return;

	ASSERT(config_admin_allowed(cfg, "chieftan") == 0, "empty admin_list denies all");

	config_free(cfg);
}

int main(void) {
	mkdir("tmp", 0755);
	log_init(NULL);
	log_info("=== config_test ===");
	test_defaults();
	test_parse();
	test_config_get();
	test_admin_allowed();
	test_admin_empty();
	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
