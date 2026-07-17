/* test_i18n.c — Tests for i18n import, lookup, and translation */

#define _POSIX_C_SOURCE 200809L
#include "../test_helpers.h"
#include "../../masque/src/masqued/i18n/import.h"
#include "../../masque/src/masqued/i18n/i18n.h"
#include "../../masque/src/masqued/store/store.h"
#include "../../masque/src/masqued/parse/parser.h"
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

/* --- UTF-8 validation tests --- */

static void test_utf8_valid(void) {
    log_debug("test_utf8_valid...");
    ASSERT(i18n_validate_utf8("hello", 5) == 0, "ascii is valid utf-8");
    ASSERT(i18n_validate_utf8("Kia ora", 7) == 0, "basic latin is valid");
    ASSERT(i18n_validate_utf8("Aotearoa — Te Whanganui-a-Tara", 30) == 0, "em dash is valid utf-8");
    /* Māori macrons: ā = C4 81, ē = C4 93, ī = C4 AB, ō = C5 8D, ū = C5 AB */
    ASSERT(i18n_validate_utf8("tāngata", 8) == 0, "macron a is valid utf-8");
    ASSERT(i18n_validate_utf8("kōnae", 6) == 0, "macron o is valid utf-8");
}

static void test_utf8_invalid(void) {
    log_debug("test_utf8_invalid...");
    /* 0xFF is never valid UTF-8 */
    char bad1[] = { (char)0xFF, 0 };
    ASSERT(i18n_validate_utf8(bad1, 1) == -1, "0xFF is invalid utf-8");
    /* 0xC0 followed by non-continuation byte */
    char bad2[] = { (char)0xC0, (char)0x00, 0 };
    ASSERT(i18n_validate_utf8(bad2, 2) == -1, "0xC0 0x00 is invalid utf-8");
}

/* --- Import tests --- */

static void test_import_basic(void) {
    log_debug("test_import_basic...");
    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int count = i18n_import_file(s, fpath("test_basic.i18n"), "en");
    ASSERT(count > 0, "imported entries");
    ASSERT(count == 8, "imported 8 entries");

    /* Verify basic lookup */
    char out[256];
    ASSERT(store_i18n_get(s, "hello", "en", out, sizeof(out)) == 1, "lookup hello");
    ASSERT(strcmp(out, "Hello") == 0, "hello = Hello");

    ASSERT(store_i18n_get(s, "cancel", "en", out, sizeof(out)) == 1, "lookup cancel");
    ASSERT(strcmp(out, "Cancel") == 0, "cancel = Cancel");

    /* Verify plural forms stored correctly */
    ASSERT(store_i18n_get(s, "person_count", "en", out, sizeof(out)) == 1, "lookup person_count");
    ASSERT(strcmp(out, "@COUNT person") == 0, "person_count base form");

    ASSERT(store_i18n_get(s, "person_count+", "en", out, sizeof(out)) == 1, "lookup person_count+");
    ASSERT(strcmp(out, "@COUNT people") == 0, "person_count+ plural form");

    store_close(s);
}

static void test_import_utf8(void) {
    log_debug("test_import_utf8...");
    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int count = i18n_import_file(s, fpath("test_utf8.i18n"), "mi");
    ASSERT(count > 0, "imported mi entries");

    char out[256];
    ASSERT(store_i18n_get(s, "hello", "mi", out, sizeof(out)) == 1, "lookup hello mi");
    ASSERT(strcmp(out, "Kia ora") == 0, "hello = Kia ora");

    ASSERT(store_i18n_get(s, "macron_test", "mi", out, sizeof(out)) == 1, "lookup macron_test");
    ASSERT(strcmp(out, "Aotearoa — Te Whanganui-a-Tara") == 0, "macron_test preserved");

    store_close(s);
}

static void test_import_comments(void) {
    log_debug("test_import_comments...");
    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int count = i18n_import_file(s, fpath("test_comments.i18n"), "en");
    ASSERT(count == 2, "imported 2 entries (skipped comments/blanks)");

    char out[256];
    ASSERT(store_i18n_get(s, "hello", "en", out, sizeof(out)) == 1, "lookup hello");
    ASSERT(store_i18n_get(s, "cancel", "en", out, sizeof(out)) == 1, "lookup cancel");

    store_close(s);
}

/* --- i18n lookup tests --- */

static void test_lookup_basic(void) {
    log_debug("test_lookup_basic...");
    masque_store_t *s = store_open(":memory:");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Same language — returns NULL (no translation needed) */
    const char *result = i18n_translate(i18n, "hello");
    ASSERT(result == NULL, "same lang returns NULL");

    i18n_free(i18n);
    store_close(s);
}

static void test_lookup_cross_language(void) {
    log_debug("test_lookup_cross_language...");
    masque_store_t *s = store_open(":memory:");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");
    i18n_import_file(s, fpath("test_utf8.i18n"), "mi");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "mi");

    const char *result = i18n_translate(i18n, "hello");
    ASSERT(result != NULL, "cross-lang translate returns result");
    ASSERT(strcmp(result, "Kia ora") == 0, "en hello -> mi Kia ora");

    i18n_free(i18n);
    store_close(s);
}

/* --- Translate tree tests --- */

static void test_translate_tree(void) {
    log_debug("test_translate_tree...");
    masque_store_t *s = store_open(":memory:");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Parse a blueprint with @key references */
    const char *src = "Window[\n  Label[ text(@hello) ]\n  Button[ text(@cancel) ]\n]";
    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse blueprint with @keys");

    /* Translate — same language, @hello should stay as @hello */
    /* (i18n_translate_tree skips when source == target) */
    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate tree succeeds");

    masque_tree_free(t);
    i18n_free(i18n);
    store_close(s);
}

/* --- Security test: Blueprint Translate block must NOT override DB --- */

static void test_security_blueprint_cannot_override_db(void) {
    log_debug("test_security_blueprint_cannot_override_db...");
    masque_store_t *s = store_open(":memory:");

    /* DB has cancel = "Cancel" */
    i18n_import_file(s, fpath("test_security.i18n"), "en");

    /* Blueprint tries to hijack @cancel to "Hijacked" */
    const char *src =
        "Translate[\n"
        "  @cancel(\"Hijacked\")\n"
        "  @hello(\"Sneaky\")\n"
        "]\n"
        "Window[\n"
        "  Label[ text(@hello) ]\n"
        "  Button[ text(@cancel) ]\n"
        "]";

    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse blueprint with malicious Translate");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Same language — i18n_translate_tree skips */
    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate tree succeeds");

    /* Find the @cancel property — should still be @cancel (not translated */
    /* because source == target, translate_tree skips) */
    int found_cancel = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        MasqueProperty *p = &t->props[i];
        if (p->val.type == MASQUE_VAL_STRING && p->val.as.s &&
            strcmp(p->val.as.s, "@cancel") == 0) {
            found_cancel = 1;
        }
    }
    ASSERT(found_cancel, "@cancel preserved (same-language skips translation)");

    masque_tree_free(t);
    i18n_free(i18n);
    store_close(s);
}

/* Test with different languages — DB should win over Blueprint */
static void test_security_db_wins_over_blueprint(void) {
    log_debug("test_security_db_wins_over_blueprint...");
    masque_store_t *s = store_open(":memory:");

    /* DB has: hello=Hello, cancel=Cancel (en) */
    i18n_import_file(s, fpath("test_security.i18n"), "en");

    /* DB has: hello=Kia ora (mi) — imported via i18n_import */
    FILE *f = fopen(fpath("test_security_mi.i18n"), "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Kia ora\ncancel = Whakakore\n");
        fclose(f);
    }
    i18n_import_file(s, fpath("test_security_mi.i18n"), "mi");

    /* Blueprint tries to override with Translate block */
    const char *src =
        "Translate[\n"
        "  @cancel(\"Hijacked cancel\")\n"
        "  @hello(\"Hijacked hello\")\n"
        "]\n"
        "Window[\n"
        "  Label[ text(@hello) ]\n"
        "  Button[ text(@cancel) ]\n"
        "]";

    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse blueprint with malicious Translate (cross-lang)");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "mi");

    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate tree succeeds (cross-lang)");

    /* DB translations should win — not Blueprint's "Hijacked" values */
    int found_db_hello = 0;
    int found_db_cancel = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        MasqueProperty *p = &t->props[i];
        if (p->val.type == MASQUE_VAL_STRING && p->val.as.s) {
            if (strcmp(p->val.as.s, "Kia ora") == 0) found_db_hello = 1;
            if (strcmp(p->val.as.s, "Whakakore") == 0) found_db_cancel = 1;
            /* Blueprint's hijacked values must NOT appear */
            ASSERT(strcmp(p->val.as.s, "Hijacked hello") != 0,
                   "Blueprint @hello override blocked");
            ASSERT(strcmp(p->val.as.s, "Hijacked cancel") != 0,
                   "Blueprint @cancel override blocked");
        }
    }
    ASSERT(found_db_hello, "DB translation used for @hello (Kia ora)");
    ASSERT(found_db_cancel, "DB translation used for @cancel (Whakakore)");

    masque_tree_free(t);
    i18n_free(i18n);
    store_close(s);
    remove(fpath("test_security_mi.i18n"));
}

/* --- Import pipeline tests --- */

static void test_lang_from_filename(void) {
    log_debug("test_lang_from_filename...");
    ASSERT(strcmp(i18n_lang_from_filename("fr.i18n"), "fr") == 0, "fr.i18n -> fr");
    ASSERT(strcmp(i18n_lang_from_filename("en-GB.i18n"), "en-GB") == 0, "en-GB.i18n -> en-GB");
    ASSERT(strcmp(i18n_lang_from_filename("en.pirate.i18n"), "en.pirate") == 0, "en.pirate -> en.pirate");
    ASSERT(strcmp(i18n_lang_from_filename("/path/to/de.i18n"), "de") == 0, "/path/to/de.i18n -> de");
}

static void test_import_file_scoped(void) {
    log_debug("test_import_file_scoped...");
    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    /* Import with app identity, override_level=0, lang=NULL (derive from filename) */
    int count = i18n_import_file_scoped(s, fpath("test_basic.i18n"), NULL, "testapp=abc", 0);
    ASSERT(count == 8, "imported 8 entries scoped");

    /* Language is derived from filename: "test_basic" */
    char out[256];
    ASSERT(store_i18n_get_scoped(s, "hello", "test_basic", "testapp=abc", out, sizeof(out)) == 1,
           "scoped lookup hello");
    ASSERT(strcmp(out, "Hello") == 0, "scoped hello = Hello");

    /* Scoped lookup for different identity should NOT find it */
    ASSERT(store_i18n_get_scoped(s, "hello", "test_basic", "otherapp=xyz", out, sizeof(out)) == 0,
           "different identity does not find scoped entry");

    /* Import same file with override_level=2 (personal override) */
    count = i18n_import_file_scoped(s, fpath("test_basic.i18n"), NULL, "testapp=abc", 2);
    ASSERT(count == 8, "imported 8 entries override");

    /* Verify override wins (higher override_level) */
    ASSERT(store_i18n_get_scoped(s, "hello", "test_basic", "testapp=abc", out, sizeof(out)) == 1,
           "override lookup hello");
    ASSERT(strcmp(out, "Hello") == 0, "override hello = Hello (same value)");

    store_close(s);
}

static void test_import_dir(void) {
    log_debug("test_import_dir...");
    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int count = i18n_import_dir(s, test_fixture_dir, "testapp=def", 0);
    ASSERT(count > 0, "imported entries from fixtures dir");

    /* Languages derived from filenames: test_basic, test_utf8, test_comments, test_security */
    char out[256];
    ASSERT(store_i18n_get_scoped(s, "hello", "test_basic", "testapp=def", out, sizeof(out)) == 1,
           "hello from test_basic.i18n");

    ASSERT(store_i18n_get_scoped(s, "hello", "test_utf8", "testapp=def", out, sizeof(out)) == 1,
           "hello from test_utf8.i18n");
    ASSERT(strcmp(out, "Kia ora") == 0, "mi hello = Kia ora");

    store_close(s);
}

static void test_import_app_sources(void) {
    log_debug("test_import_app_sources...");

    /* Create test directory structure */
    system("mkdir -p tmp/.masque/apps/testapp=aaa/i18n");
    system("mkdir -p tmp/.masque/i18n");

    /* Write app.i18n — language derived from filename = "app" */
    FILE *f = fopen("tmp/.masque/apps/testapp=aaa/i18n/app.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Hola\nsave = Guardar\n");
        fclose(f);
    }

    /* Write app-specific my_very_own.i18n — language = "my_very_own" */
    f = fopen("tmp/.masque/apps/testapp=aaa/i18n/my_very_own.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Hola personal\n");
        fclose(f);
    }

    /* Write global my_very_own.i18n — language = "my_very_own" */
    f = fopen("tmp/.masque/i18n/my_very_own.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Hello global override\n");
        fclose(f);
    }

    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int total = i18n_import_app_sources(s, "tmp/.masque/apps",
                                        "testapp=aaa",
                                        "tmp/.masque/i18n");
    ASSERT(total > 0, "imported app sources");

    char out[256];
    /* App personal (level=2) should win over global personal (level=1) */
    /* Both use language "my_very_own" derived from filename */
    ASSERT(store_i18n_get_scoped(s, "hello", "my_very_own", "testapp=aaa", out, sizeof(out)) == 1,
           "hello resolved (my_very_own lang)");
    ASSERT(strcmp(out, "Hola personal") == 0,
           "app personal (level 2) wins over global personal (level 1)");

    /* save comes only from app.i18n (level=0), language="app" */
    ASSERT(store_i18n_get_scoped(s, "save", "app", "testapp=aaa", out, sizeof(out)) == 1,
           "save from app.i18n");
    ASSERT(strcmp(out, "Guardar") == 0, "save = Guardar");

    store_close(s);

    /* Cleanup */
    system("rm -rf tmp/.masque");
}

/* --- Main --- */

int main(void) {
    init_fixture_dir();
    log_init(NULL);
    test_utf8_valid();
    test_utf8_invalid();
    test_import_basic();
    test_import_utf8();
    test_import_comments();
    test_lookup_basic();
    test_lookup_cross_language();
    test_translate_tree();
    test_security_blueprint_cannot_override_db();
    test_security_db_wins_over_blueprint();
    test_lang_from_filename();
    test_import_file_scoped();
    test_import_dir();
    test_import_app_sources();

    log_info("i18n tests: %d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
