/* test_i18n.c — Tests for i18n import, lookup, and translation */

#include "../../src/masqued/i18n/import.h"
#include "../../src/masqued/i18n/i18n.h"
#include "../../src/masqued/store/store.h"
#include "../../src/masqued/parse/parser.h"
#include "../../src/log.h"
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

    int count = i18n_import_file(s, "fixtures/test_basic.i18n", "en");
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
    ASSERT(strcmp(out, "@count person") == 0, "person_count base form");

    ASSERT(store_i18n_get(s, "person_count+", "en", out, sizeof(out)) == 1, "lookup person_count+");
    ASSERT(strcmp(out, "@count people") == 0, "person_count+ plural form");

    store_close(s);
}

static void test_import_utf8(void) {
    log_debug("test_import_utf8...");
    masque_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int count = i18n_import_file(s, "fixtures/test_utf8.i18n", "mi");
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

    int count = i18n_import_file(s, "fixtures/test_comments.i18n", "en");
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
    i18n_import_file(s, "fixtures/test_basic.i18n", "en");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Same language — returns original input, no translation */
    const char *result = i18n_translate(i18n, "hello");
    ASSERT(result != NULL, "translate returns result");
    ASSERT(strcmp(result, "hello") == 0, "same lang returns input unchanged");

    i18n_free(i18n);
    store_close(s);
}

static void test_lookup_cross_language(void) {
    log_debug("test_lookup_cross_language...");
    masque_store_t *s = store_open(":memory:");
    i18n_import_file(s, "fixtures/test_basic.i18n", "en");
    i18n_import_file(s, "fixtures/test_utf8.i18n", "mi");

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
    i18n_import_file(s, "fixtures/test_basic.i18n", "en");

    masque_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Parse a blueprint with @key references */
    const char *src = "Window[\n  Label[ text(@hello) ]\n  Button[ text(@cancel) ]\n]";
    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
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
    i18n_import_file(s, "fixtures/test_security.i18n", "en");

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
    MasqueTree *t = masque_parse(src, &err, &line, &col);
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
    i18n_import_file(s, "fixtures/test_security.i18n", "en");

    /* DB has: hello=Kia ora (mi) — imported via i18n_import */
    FILE *f = fopen("fixtures/test_security_mi.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Kia ora\ncancel = Whakakore\n");
        fclose(f);
    }
    i18n_import_file(s, "fixtures/test_security_mi.i18n", "mi");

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
    MasqueTree *t = masque_parse(src, &err, &line, &col);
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
    remove("fixtures/test_security_mi.i18n");
}

/* --- Main --- */

int main(void) {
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

    log_info("i18n tests: %d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
