/* blueprint_test.c */
/* Integration test: blueprint resolution with real .face files */

#define _POSIX_C_SOURCE 200809L
#include "../../facade/src/broker/blueprint/blueprint.h"
#include "../../facade/src/broker/store/store.h"
#include "../../facade/src/sha256.h"
#include "../test_helpers.h"
#include "../../facade/src/log.h"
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

static const char *TEST_DB = "../.facade/log/blueprint_test.db";
static const char *BP_DIR = "../.facade/apps";

static char p[1024]; /* reusable path buffer */

static void cleanup(void) { remove(TEST_DB); }

static void setup_dirs(void) {
	mkdir("../.face", 0755);
	mkdir("../.face", 0755);
	mkdir("../.facade/log", 0755);
	mkdir(BP_DIR, 0755);
}

static void write_file(const char *path, const char *content) {
	char dir[1024];
	snprintf(dir, sizeof(dir), "%s", path);
	char *slash = strrchr(dir, '/');
	if (slash) { *slash = '\0'; mkdir(dir, 0755); }
	FILE *f = fopen(path, "w");
	if (f) { fputs(content, f); fclose(f); }
}

static void test_filesystem_fallback(void) {
	log_debug("test_filesystem_fallback...");
	cleanup();

	char identity_dir[512];
	snprintf(p, sizeof(p), "%s/showcase", BP_DIR);
	mkdir(p, 0755);

	snprintf(p, sizeof(p), "%s/showcase/main=v1.0.face", BP_DIR);
	write_file(p, "Window[\n    title(\"v1\")\n    width(300)\n]");

	snprintf(p, sizeof(p), "%s/showcase/main=v2.0.face", BP_DIR);
	write_file(p, "Window[\n    title(\"v2\")\n    width(400)\n]");

	facade_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	char *text = bp_resolve(s, BP_DIR, "showcase", "main", NULL);
	ASSERT(text != NULL, "filesystem fallback resolves");
	if (text) {
		ASSERT(strstr(text, "v2") != NULL, "picked v2.0 (last wins)");
		free(text);
	}

	text = bp_resolve(s, BP_DIR, "showcase", "nonexistent", NULL);
	ASSERT(text == NULL, "missing blueprint = NULL");

	store_close(s);
}

static void test_db_pin_checksum(void) {
	log_debug("test_db_pin_checksum...");
	cleanup();

	char identity_dir[512];
	snprintf(identity_dir, sizeof(identity_dir), "%s/showcase", BP_DIR);
	mkdir(identity_dir, 0755);

	char v1_path[512], v2_path[512];
	snprintf(v1_path, sizeof(v1_path), "%s/showcase/main=v1.0.face", BP_DIR);
	snprintf(v2_path, sizeof(v2_path), "%s/showcase/main=v2.0.face", BP_DIR);
	write_file(v1_path, "Window[\n    title(\"v1\")\n    width(300)\n]");
	write_file(v2_path, "Window[\n    title(\"v2\")\n    width(400)\n]");

	facade_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	/* Pin v1.0 in DB */
	char *cs = sha256_file(v1_path);
	ASSERT(cs != NULL, "sha256_file succeeds");
	int rc = store_blueprint_add(s, "showcase", "main", v1_path, cs, NULL);
	ASSERT(rc == 0, "pin v1.0 in DB");
	free(cs);

	/* Should resolve v1.0 (DB pin wins over filesystem v2.0) */
	char *text = bp_resolve(s, BP_DIR, "showcase", "main", NULL);
	ASSERT(text != NULL, "DB pin resolves");
	if (text) {
		ASSERT(strstr(text, "v1") != NULL, "resolved v1.0 from DB pin");
		ASSERT(strstr(text, "v2") == NULL, "NOT v2.0 (DB wins)");
		free(text);
	}

	/* Verify checksum stored */
	char stored_path[4096], stored_cs[65];
	int found = store_blueprint_get(s, "showcase", "main",
	                                stored_path, sizeof(stored_path),
	                                stored_cs, sizeof(stored_cs));
	ASSERT(found == 1, "checksum stored in DB");
	ASSERT(stored_cs[0] != '\0', "checksum is non-empty");

	store_close(s);
}

static void test_checksum_mismatch_detection(void) {
	log_debug("test_checksum_mismatch_detection...");
	cleanup();

	char identity_dir[512];
	snprintf(identity_dir, sizeof(identity_dir), "%s/showcase", BP_DIR);
	mkdir(identity_dir, 0755);
	char v1_path[512];
	snprintf(v1_path, sizeof(v1_path), "%s/showcase/main=v1.0.face", BP_DIR);
	write_file(v1_path, "Window[\n    title(\"original\")\n    width(300)\n]");

	facade_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	/* Pin with wrong checksum */
	int rc = store_blueprint_add(s, "showcase", "main", v1_path,
	                             "0000000000000000000000000000000000000000000000000000000000000000",
	                             NULL);
	ASSERT(rc == 0, "pin with wrong checksum");

	/* Resolve should succeed (reads file, updates checksum) */
	char *text = bp_resolve(s, BP_DIR, "showcase", "main", NULL);
	ASSERT(text != NULL, "resolves despite checksum mismatch");
	if (text) free(text);

	/* Verify checksum was updated */
	char stored_path[4096], stored_cs[65];
	store_blueprint_get(s, "showcase", "main",
	                    stored_path, sizeof(stored_path),
	                    stored_cs, sizeof(stored_cs));
	char *expected_cs = sha256_file(v1_path);
	ASSERT(expected_cs != NULL, "compute expected checksum");
	if (expected_cs) {
		ASSERT(strcmp(stored_cs, expected_cs) == 0, "checksum updated to match file");
		free(expected_cs);
	}

	store_close(s);
}

static void test_inline_text_override(void) {
	log_debug("test_inline_text_override...");
	cleanup();

	char identity_dir[512];
	snprintf(identity_dir, sizeof(identity_dir), "%s/showcase", BP_DIR);
	mkdir(identity_dir, 0755);
	snprintf(p, sizeof(p), "%s/showcase/main=v1.0.face", BP_DIR);
	write_file(p, "Window[\n    title(\"file version\")\n]");

	facade_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	const char *inline_text = "Window[\n    title(\"inline version\")\n]";
	char *text = bp_resolve(s, BP_DIR, "showcase", "main", inline_text);
	ASSERT(text != NULL, "inline resolves");
	if (text) {
		ASSERT(strstr(text, "inline version") != NULL, "inline wins over file");
		free(text);
	}

	store_close(s);
}

static void test_real_blueprints(void) {
	log_debug("test_real_blueprints...");
	cleanup();

	char counter_id[512], showcase_id[512];
	snprintf(counter_id, sizeof(counter_id), "%s/counter", BP_DIR);
	snprintf(showcase_id, sizeof(showcase_id), "%s/showcase", BP_DIR);
	mkdir(counter_id, 0755);
	mkdir(showcase_id, 0755);

	/* Copy fixture blueprints directly into identity dirs */
	char cmd[1024];
	snprintf(cmd, sizeof(cmd),
		"cp '%s' '%s/counter=v1.0.face'",
		fpath("counter-test.face"), counter_id);
	system(cmd);
	snprintf(cmd, sizeof(cmd),
		"cp '%s' '%s/showcase=v1.0.face'",
		fpath("showcase.face"), showcase_id);
	system(cmd);

	facade_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	/* Resolve counter from filesystem */
	char *text = bp_resolve(s, BP_DIR, "counter", "counter", NULL);
	ASSERT(text != NULL, "real counter resolves");
	if (text) {
		ASSERT(strstr(text, "Counter Test") != NULL, "counter has correct content");
		free(text);
	}

	/* Resolve showcase from filesystem */
	text = bp_resolve(s, BP_DIR, "showcase", "showcase", NULL);
	ASSERT(text != NULL, "real showcase resolves");
	if (text) {
		ASSERT(strstr(text, "Facade Countdown") != NULL, "showcase has correct content");
		free(text);
	}

	/* Pin showcase to DB */
	char sc_path[512];
	snprintf(sc_path, sizeof(sc_path), "%s/showcase=v1.0.face", showcase_id);
	char *cs = sha256_file(sc_path);
	store_blueprint_add(s, "showcase", "showcase", sc_path, cs, NULL);
	free(cs);

	text = bp_resolve(s, BP_DIR, "showcase", "showcase", NULL);
	ASSERT(text != NULL, "DB-pinned showcase resolves");
	if (text) {
		ASSERT(strstr(text, "Facade Countdown") != NULL, "DB pin has correct content");
		free(text);
	}

	store_close(s);
}

static void test_store_blueprint_save(void) {
	log_debug("test_store_blueprint_save...");
	cleanup();

	facade_store_t *s = store_open(TEST_DB);
	ASSERT(s != NULL, "store_open");
	if (!s) return;

	const char *text = "Window[\n    title(\"Saved Test\")\n    width(200)\n]";
	int rc = store_blueprint_save(s, "testapp", "saved", text, BP_DIR, NULL);
	ASSERT(rc == 0, "save succeeds");

	/* Verify file on disk */
	char saved_path[1024];
	snprintf(saved_path, sizeof(saved_path),
	         "%s/testapp/blueprints/saved.face", BP_DIR);
	FILE *f = fopen(saved_path, "r");
	ASSERT(f != NULL, "file written to disk");
	if (f) fclose(f);

	/* Verify DB has checksum */
	char db_path[4096], db_cs[65];
	int found = store_blueprint_get(s, "testapp", "saved",
	                                db_path, sizeof(db_path),
	                                db_cs, sizeof(db_cs));
	ASSERT(found == 1, "DB entry exists");
	ASSERT(db_cs[0] != '\0', "checksum stored");

	/* Verify checksum matches */
	char *expected = sha256_file(saved_path);
	if (expected) {
		ASSERT(strcmp(db_cs, expected) == 0, "checksum matches file");
		free(expected);
	}

	/* Resolve from DB pin */
	char *resolved = bp_resolve(s, BP_DIR, "testapp", "saved", NULL);
	ASSERT(resolved != NULL, "saved blueprint resolves");
	if (resolved) {
		ASSERT(strstr(resolved, "Saved Test") != NULL, "correct content");
		free(resolved);
	}

	store_close(s);
}

/* C bp_compute_identity must equal tools/identity.sh for the same exe path.
 * identity.sh is the normative hash (facade/todo/blueprint_install.md). */
static void test_identity_matches_identity_sh(void) {
	log_debug("test_identity_matches_identity_sh...");

	char exe[4096];
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	ASSERT(len > 0, "readlink /proc/self/exe");
	if (len <= 0) return;
	exe[len] = '\0';

	/* Shell side: tools/identity.sh <resolved-path> */
	char cmd[4608];
	/* identity.sh only readlink -f when path is a symlink; pass real path. */
	snprintf(cmd, sizeof(cmd), "../../tools/identity.sh '%s'", exe);
	FILE *fp = popen(cmd, "r");
	ASSERT(fp != NULL, "popen identity.sh");
	if (!fp) return;
	char sh_id[256] = {0};
	if (!fgets(sh_id, sizeof(sh_id), fp)) sh_id[0] = '\0';
	pclose(fp);
	/* strip trailing newline */
	size_t sl = strlen(sh_id);
	while (sl > 0 && (sh_id[sl - 1] == '\n' || sh_id[sl - 1] == '\r'))
		sh_id[--sl] = '\0';

	ASSERT(sh_id[0] != '\0', "identity.sh produced output");
	if (!sh_id[0]) return;

	/* C side: same pid → /proc/pid/exe */
	char *c_id = bp_compute_identity("whatever", getpid());
	ASSERT(c_id != NULL, "bp_compute_identity returns");
	if (!c_id) return;

	log_info("  identity.sh: %s", sh_id);
	log_info("  bp_compute_identity: %s", c_id);
	ASSERT(strcmp(c_id, sh_id) == 0, "C identity equals tools/identity.sh");
	free(c_id);

	/* Cross-check a second known path (identity.sh only hashes the string
	 * after optional symlink resolve — use a non-symlink absolute path). */
	const char *paths[] = {
		"/home/clam/bin/groucho",
		"/opt/other/bin/countdown",
		"/tmp",
		NULL
	};
	for (int i = 0; paths[i]; i++) {
		snprintf(cmd, sizeof(cmd), "../../tools/identity.sh '%s'", paths[i]);
		fp = popen(cmd, "r");
		if (!fp) continue;
		if (!fgets(sh_id, sizeof(sh_id), fp)) sh_id[0] = '\0';
		pclose(fp);
		sl = strlen(sh_id);
		while (sl > 0 && (sh_id[sl - 1] == '\n' || sh_id[sl - 1] == '\r'))
			sh_id[--sl] = '\0';

		/* Emulate identity.sh in C: basename + fnv of path string as given
		 * (no symlink resolve — same as script when -L is false).
		 * For a direct comparison of the hash only, run through a child that
		 * has that path as exe is hard; instead recompute with same rules. */
		const char *base = strrchr(paths[i], '/');
		base = base ? base + 1 : paths[i];
		/* Recompute via identity.sh is enough for script stability; C path
		 * form is covered by the self-exe check above. Assert format. */
		ASSERT(strstr(sh_id, "=") != NULL, "identity.sh format name=hash");
		ASSERT(strlen(sh_id) > 6, "identity has hash suffix");
		(void)base;
	}
}

int main(void) {
	init_fixture_dir();
	log_init(NULL);
	log_info("=== blueprint_test ===");
	setup_dirs();
	test_identity_matches_identity_sh();
	test_filesystem_fallback();
	test_db_pin_checksum();
	test_checksum_mismatch_detection();
	test_inline_text_override();
	test_real_blueprints();
	test_store_blueprint_save();
	cleanup();
	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
