/* test_i18n.c — Tests for i18n import, lookup, and translation */

#define _POSIX_C_SOURCE 200809L
#include "../test_helpers.h"
#include "../../facade/src/broker/i18n/import.h"
#include "../../facade/src/broker/i18n/i18n.h"
#include "../../facade/src/broker/store/store.h"
#include "../../facade/src/broker/parse/parser.h"
#include "../../facade/src/log.h"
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
    facade_store_t *s = store_open(":memory:");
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
    facade_store_t *s = store_open(":memory:");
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
    facade_store_t *s = store_open(":memory:");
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
    facade_store_t *s = store_open(":memory:");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Same language still resolves DB overrides (personal/admin) */
    const char *result = i18n_translate(i18n, "hello");
    ASSERT(result != NULL, "same lang returns DB override");
    ASSERT(result && strcmp(result, "Hello") == 0, "same lang hello = Hello");

    /* Missing key → NULL (Blueprint TransMap fills at tree level) */
    result = i18n_translate(i18n, "no_such_key");
    ASSERT(result == NULL, "missing key returns NULL");

    i18n_free(i18n);
    store_close(s);
}

static void test_lookup_cross_language(void) {
    log_debug("test_lookup_cross_language...");
    facade_store_t *s = store_open(":memory:");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");
    i18n_import_file(s, fpath("test_utf8.i18n"), "mi");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "mi");

    const char *result = i18n_translate(i18n, "hello");
    ASSERT(result != NULL, "cross-lang translate returns result");
    ASSERT(strcmp(result, "Kia ora") == 0, "en hello -> mi Kia ora");

    i18n_free(i18n);
    store_close(s);
}

/* Apps write packs under the HELLO name ("demonstrator"), not the
 * hashed exe identity ("python3=hash"). Lookup must try name first. */
static void test_lookup_app_name_scope(void) {
    log_debug("test_lookup_app_name_scope...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(i18n_import_file_scoped(s, fpath("test_basic.i18n"), "en",
                                  "demonstrator", 0) > 0,
           "import under app_name");
    ASSERT(i18n_import_file_scoped(s, fpath("test_utf8.i18n"), "mi",
                                  "python3=abcd1234", 0) > 0,
           "import under hashed identity");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");
    i18n_set_app_name(i18n, "demonstrator");
    i18n_set_app_identity(i18n, "python3=abcd1234");

    const char *result = i18n_translate(i18n, "hello");
    ASSERT(result != NULL, "name-scoped lookup finds row");
    ASSERT(result && strcmp(result, "Hello") == 0, "name beats missing identity row");

    /* Identity-scoped rows still resolve when name has no hit. */
    i18n_set_target_lang(i18n, "mi");
    result = i18n_translate(i18n, "hello");
    ASSERT(result != NULL, "identity-scoped fallback finds row");
    ASSERT(result && strcmp(result, "Kia ora") == 0, "identity fallback = Kia ora");

    i18n_free(i18n);
    store_close(s);
}

/* --- Translate tree tests --- */

static void test_translate_tree(void) {
    log_debug("test_translate_tree...");
    facade_store_t *s = store_open(":memory:");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Parse a blueprint with @key references */
    const char *src = "Window[\n  Label[ text(@hello) ]\n  Button[ text(@cancel) ]\n]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse blueprint with @keys");

    /* Same language — DB override wins; Blueprint supplies source strings */
    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate tree succeeds");

    int found_hello = 0, found_cancel = 0, leftover_at = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
        if (strcmp(p->val.as.s, "Hello") == 0) found_hello = 1;
        if (strcmp(p->val.as.s, "Cancel") == 0) found_cancel = 1;
        if (p->val.as.s[0] == '@') leftover_at = 1;
    }
    ASSERT(found_hello, "@hello resolved from DB");
    ASSERT(found_cancel, "@cancel resolved from DB");
    ASSERT(!leftover_at, "no unresolved @keys after translate");

    facade_tree_free(t);
    i18n_free(i18n);
    store_close(s);
}

/* --- Security test: Blueprint Translate block must NOT override DB --- */

static void test_security_blueprint_cannot_override_db(void) {
    log_debug("test_security_blueprint_cannot_override_db...");
    facade_store_t *s = store_open(":memory:");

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
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse blueprint with malicious Translate");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* Same language — DB wins over Blueprint (no hijack) */
    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate tree succeeds");

    int found_cancel = 0, found_hello = 0, hijacked = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
        if (strcmp(p->val.as.s, "Cancel") == 0) found_cancel = 1;
        if (strcmp(p->val.as.s, "Hello") == 0) found_hello = 1;
        if (strstr(p->val.as.s, "Hijacked") || strstr(p->val.as.s, "Sneaky"))
            hijacked = 1;
    }
    ASSERT(found_cancel, "DB @cancel wins (Cancel)");
    ASSERT(found_hello, "DB @hello wins (Hello)");
    ASSERT(!hijacked, "Blueprint hijack blocked");

    facade_tree_free(t);
    i18n_free(i18n);
    store_close(s);
}

/* Test with different languages — DB should win over Blueprint */
static void test_security_db_wins_over_blueprint(void) {
    log_debug("test_security_db_wins_over_blueprint...");
    facade_store_t *s = store_open(":memory:");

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
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse blueprint with malicious Translate (cross-lang)");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "mi");

    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate tree succeeds (cross-lang)");

    /* DB translations should win — not Blueprint's "Hijacked" values */
    int found_db_hello = 0;
    int found_db_cancel = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type == FACADE_VAL_STRING && p->val.as.s) {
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

    facade_tree_free(t);
    i18n_free(i18n);
    store_close(s);
    remove(fpath("test_security_mi.i18n"));
}

/* --- Import pipeline tests --- */

static void test_lang_from_filename(void) {
    log_debug("test_lang_from_filename...");
    char buf[128];
    ASSERT(strcmp(i18n_lang_from_filename("fr.i18n", buf, sizeof(buf)), "fr") == 0, "fr.i18n -> fr");
    ASSERT(strcmp(i18n_lang_from_filename("en-GB.i18n", buf, sizeof(buf)), "en-GB") == 0, "en-GB.i18n -> en-GB");
    ASSERT(strcmp(i18n_lang_from_filename("en.pirate.i18n", buf, sizeof(buf)), "en.pirate") == 0, "en.pirate -> en.pirate");
    ASSERT(strcmp(i18n_lang_from_filename("/path/to/de.i18n", buf, sizeof(buf)), "de") == 0, "/path/to/de.i18n -> de");
}

static void test_import_file_scoped(void) {
    log_debug("test_import_file_scoped...");
    facade_store_t *s = store_open(":memory:");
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
    facade_store_t *s = store_open(":memory:");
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
    system("mkdir -p ../.facade/apps/testapp=aaa/i18n");
    system("mkdir -p ../.facade/i18n");

    /* Language packs — language from filename, not "app" */
    FILE *f = fopen("../.facade/apps/testapp=aaa/i18n/en.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Hello\nsave = Save\n");
        fclose(f);
    }
    f = fopen("../.facade/apps/testapp=aaa/i18n/fr.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Bonjour\nsave = Enregistrer\n");
        fclose(f);
    }

    /* Legacy trap file — must be ignored by import_dir */
    f = fopen("../.facade/apps/testapp=aaa/i18n/app.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Hola trap\nsave = Guardar trap\n");
        fclose(f);
    }

    /* App personal — imported under active target lang (fr), not "my_very_own" */
    f = fopen("../.facade/apps/testapp=aaa/i18n/my_very_own.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Salut perso\n");
        fclose(f);
    }

    /* Global personal at ~/.facade/my_very_own.i18n (parent of apps/) */
    f = fopen("../.facade/my_very_own.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nhello = Salut global\n");
        fclose(f);
    }

    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int total = i18n_import_app_sources(s, "../.facade/apps",
                                        "testapp=aaa",
                                        "../.facade/i18n",
                                        "fr");
    ASSERT(total > 0, "imported app sources");

    char out[256];
    /* Pack languages from filenames (save is not in my_very_own) */
    ASSERT(store_i18n_get_scoped(s, "save", "en", "testapp=aaa", out, sizeof(out)) == 1,
           "save en from en.i18n");
    ASSERT(strcmp(out, "Save") == 0, "en save = Save");
    ASSERT(store_i18n_get_scoped(s, "save", "fr", "testapp=aaa", out, sizeof(out)) == 1,
           "save fr from fr.i18n");
    ASSERT(strcmp(out, "Enregistrer") == 0, "fr save = Enregistrer");

    /* app.i18n trap ignored — no lang "app" */
    ASSERT(store_i18n_get_scoped(s, "hello", "app", "testapp=aaa", out, sizeof(out)) == 0,
           "app.i18n trap not imported as lang app");

    /* my_very_own under target fr: app level 2 beats pack level 0 and global level 1 */
    ASSERT(store_i18n_get_scoped(s, "hello", "fr", "testapp=aaa", out, sizeof(out)) == 1,
           "my_very_own resolved under fr");
    ASSERT(strcmp(out, "Salut perso") == 0,
           "app personal (level 2) wins over pack/global under fr");

    /* Global my_very_own alone would apply if app personal missing —
       verify global file was read at level 1 via a key only there */
    f = fopen("../.facade/my_very_own.i18n", "w");
    if (f) {
        fprintf(f, "[translations]\nonly_global = Unique\n");
        fclose(f);
    }
    /* re-import to pick up the extra key */
    total = i18n_import_app_sources(s, "../.facade/apps",
                                    "testapp=aaa",
                                    "../.facade/i18n",
                                    "fr");
    ASSERT(store_i18n_get_scoped(s, "only_global", "fr", "testapp=aaa", out, sizeof(out)) == 1,
           "global my_very_own key under fr");
    ASSERT(strcmp(out, "Unique") == 0, "global value");

    store_close(s);

    /* Cleanup */
    system("rm -rf ../.facade/apps/testapp=aaa");
    system("rm -f ../.facade/my_very_own.i18n ../.facade/i18n/my_very_own.i18n");
}

/* --- Interpolation (Phase 2) --- */

static void test_interpolate_pure(void) {
    log_debug("test_interpolate_pure...");

    const char *names[] = { "count", "USERNAME" };
    const char *vals[]  = { "42", "Ada" };

    char *s = i18n_interpolate("Hello, @USERNAME", names, vals, 2);
    ASSERT(s != NULL, "interpolate returns");
    ASSERT(s && strcmp(s, "Hello, Ada") == 0, "USERNAME → Ada");
    free(s);

    /* bind("count") matches @COUNT case-insensitively */
    s = i18n_interpolate("@COUNT items", names, vals, 2);
    ASSERT(s && strcmp(s, "42 items") == 0, "COUNT → 42 (case-insensitive)");
    free(s);

    /* Unknown uppercase left as-is */
    s = i18n_interpolate("x @NOPE y", names, vals, 2);
    ASSERT(s && strcmp(s, "x @NOPE y") == 0, "unknown @NOPE kept");
    free(s);

    /* Lowercase not treated as var (translation-key convention) */
    s = i18n_interpolate("keep @count lower", names, vals, 2);
    ASSERT(s && strcmp(s, "keep @count lower") == 0, "lowercase @count kept");
    free(s);

    /* No @ → still returns a copy */
    s = i18n_interpolate("plain", names, vals, 2);
    ASSERT(s && strcmp(s, "plain") == 0, "plain copy");
    free(s);
}

static void test_translate_tree_interpolate(void) {
    log_debug("test_translate_tree_interpolate...");

    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open store");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* @person_count → plural form people (count=7); @COUNT seeded from Var */
    const char *src =
        "Window[\n"
        "  Label[ text(@person_count) Var[ bind(\"count\") default(\"7\") ] ]\n"
        "  Label[ text(\"Hi @USERNAME\") ]\n"
        "]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse interpolate blueprint");

    int rc = i18n_translate_tree(i18n, t);
    ASSERT(rc == 0, "translate+interpolate succeeds");

    int seeded = 0, username_left = 0, leftover_count = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
        if (strcmp(p->val.as.s, "7 people") == 0) seeded = 1;
        if (strcmp(p->val.as.s, "Hi @USERNAME") == 0) username_left = 1;
        if (strstr(p->val.as.s, "@COUNT")) leftover_count = 1;
    }
    ASSERT(seeded, "@COUNT seeded; plural pick people (count=7)");
    ASSERT(username_left, "@USERNAME without default left for face");
    ASSERT(!leftover_count, "no leftover @COUNT after seed");

    facade_tree_free(t);
    i18n_free(i18n);
    store_close(s);
}

/* --- Pluralization (Phase 3) --- */

static void test_plural_predicates(void) {
    log_debug("test_plural_predicates...");

    /* zero_is_plural=1 (English): 0 plural, 1 singular, n plural */
    ASSERT(i18n_is_plural(0, 1) == 1, "0 is plural when zero_is_plural");
    ASSERT(i18n_is_plural(1, 1) == 0, "1 is singular");
    ASSERT(i18n_is_plural(5, 1) == 1, "5 is plural");
    ASSERT(i18n_is_plural(-3, 1) == 1, "negative is plural");

    /* zero_is_plural=0: only count!=1 (and !=0) is plural */
    ASSERT(i18n_is_plural(0, 0) == 0, "0 singular when not zero_is_plural");
    ASSERT(i18n_is_plural(1, 0) == 0, "1 singular");
    ASSERT(i18n_is_plural(5, 0) == 1, "5 plural");

    /* (s) sugar */
    char *s = i18n_apply_s("item(s)", 0);
    ASSERT(s && strcmp(s, "item") == 0, "singular strips (s)");
    free(s);
    s = i18n_apply_s("item(s)", 1);
    ASSERT(s && strcmp(s, "items") == 0, "plural (s)→s");
    free(s);
    ASSERT(i18n_apply_s("person", 0) == NULL, "no (s) → NULL");
    ASSERT(i18n_apply_s("person", 1) == NULL, "no (s) plural → NULL");
}

static void test_plural_lookup(void) {
    log_debug("test_plural_lookup...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open store");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* No count → base form, no (s) transform */
    const char *r = i18n_translate(i18n, "person_count");
    ASSERT(r && strcmp(r, "@COUNT person") == 0, "no count → base person");
    r = i18n_translate(i18n, "item_count");
    ASSERT(r && strcmp(r, "@COUNT item(s)") == 0, "no count → raw (s)");

    /* Singular */
    i18n_set_count(i18n, 1);
    r = i18n_translate(i18n, "person_count");
    ASSERT(r && strcmp(r, "@COUNT person") == 0, "count=1 → person");
    r = i18n_translate(i18n, "item_count");
    ASSERT(r && strcmp(r, "@COUNT item") == 0, "count=1 → item (strip s)");

    /* Plural */
    i18n_set_count(i18n, 5);
    r = i18n_translate(i18n, "person_count");
    ASSERT(r && strcmp(r, "@COUNT people") == 0, "count=5 → people (key+)");
    r = i18n_translate(i18n, "item_count");
    ASSERT(r && strcmp(r, "@COUNT items") == 0, "count=5 → items (s kept)");

    /* zero_is_plural: 0 → plural */
    i18n_set_count(i18n, 0);
    r = i18n_translate(i18n, "person_count");
    ASSERT(r && strcmp(r, "@COUNT people") == 0, "count=0 → people");

    /* zero_is_plural off: 0 → singular base */
    i18n_set_zero_is_plural(i18n, 0);
    r = i18n_translate(i18n, "person_count");
    ASSERT(r && strcmp(r, "@COUNT person") == 0, "count=0 zero_off → person");

    i18n_clear_count(i18n);
    r = i18n_translate(i18n, "person_count");
    ASSERT(r && strcmp(r, "@COUNT person") == 0, "cleared count → base");

    i18n_free(i18n);
    store_close(s);
}

static void test_plural_tree_auto_count(void) {
    log_debug("test_plural_tree_auto_count...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open store");
    i18n_import_file(s, fpath("test_basic.i18n"), "en");

    facade_i18n_t *i18n = i18n_create(s);
    i18n_set_source_lang(i18n, "en");
    i18n_set_target_lang(i18n, "en");

    /* count=1 → singular person + (s) strip on item */
    const char *src1 =
        "Window[\n"
        "  Label[ text(@person_count) Var[ bind(\"count\") default(\"1\") ] ]\n"
        "  Label[ text(@item_count) Var[ bind(\"count\") default(\"1\") ] ]\n"
        "]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src1, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse singular tree");
    ASSERT(i18n_translate_tree(i18n, t) == 0, "translate singular");

    int person = 0, item = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
        if (strcmp(p->val.as.s, "1 person") == 0) person = 1;
        if (strcmp(p->val.as.s, "1 item") == 0) item = 1;
    }
    ASSERT(person, "auto count=1 → \"1 person\"");
    ASSERT(item, "auto count=1 → \"1 item\" ((s) strip)");
    facade_tree_free(t);

    /* count=3 → plural people / items */
    const char *src3 =
        "Window[\n"
        "  Label[ text(@person_count) Var[ bind(\"count\") default(\"3\") ] ]\n"
        "  Label[ text(@item_count) Var[ bind(\"count\") default(\"3\") ] ]\n"
        "]";
    t = facade_parse(src3, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse plural tree");
    ASSERT(i18n_translate_tree(i18n, t) == 0, "translate plural");

    person = 0; item = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
        if (strcmp(p->val.as.s, "3 people") == 0) person = 1;
        if (strcmp(p->val.as.s, "3 items") == 0) item = 1;
    }
    ASSERT(person, "auto count=3 → \"3 people\"");
    ASSERT(item, "auto count=3 → \"3 items\"");
    facade_tree_free(t);

    /* Auto count cleared after tree — next tree without count uses base */
    const char *src_none = "Window[ Label[ text(@person_count) ] ]";
    t = facade_parse(src_none, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse no-count tree");
    ASSERT(i18n_translate_tree(i18n, t) == 0, "translate no-count");
    person = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->val.type == FACADE_VAL_STRING && p->val.as.s &&
            strcmp(p->val.as.s, "@COUNT person") == 0)
            person = 1;
    }
    ASSERT(person, "auto count cleared → base form");
    facade_tree_free(t);

    i18n_free(i18n);
    store_close(s);
}

/* --- Export --- */

static void test_export_roundtrip(void) {
    log_debug("test_export_roundtrip...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    int n = i18n_import_file(s, fpath("test_basic.i18n"), "en");
    ASSERT(n == 8, "imported 8 entries");

    system("mkdir -p tmp");
    const char *out = "tmp/export_en.i18n";
    remove(out);

    int exported = i18n_export_file(s, out, "en");
    ASSERT(exported == 8, "exported 8 entries");

    /* File must exist and contain plural pair as += */
    FILE *f = fopen(out, "r");
    ASSERT(f != NULL, "export file exists");
    if (f) {
        char buf[4096];
        size_t got = fread(buf, 1, sizeof(buf) - 1, f);
        buf[got] = '\0';
        fclose(f);
        ASSERT(strstr(buf, "[translations]") != NULL, "has [translations]");
        ASSERT(strstr(buf, "hello = Hello") != NULL, "has hello = Hello");
        ASSERT(strstr(buf, "person_count = @COUNT person") != NULL, "has singular =");
        ASSERT(strstr(buf, "person_count += @COUNT people") != NULL, "has plural +=");
        ASSERT(strstr(buf, "person_count +=") != NULL || strstr(buf, "+=") != NULL, "uses +=");
    }

    /* Re-import into a fresh store — values must match */
    facade_store_t *s2 = store_open(":memory:");
    ASSERT(s2 != NULL, "open second store");
    int n2 = i18n_import_file(s2, out, "en");
    ASSERT(n2 == 8, "reimported 8 entries");

    char a[256], b[256];
    ASSERT(store_i18n_get(s, "hello", "en", a, sizeof(a)) == 1, "orig hello");
    ASSERT(store_i18n_get(s2, "hello", "en", b, sizeof(b)) == 1, "roundtrip hello");
    ASSERT(strcmp(a, b) == 0, "hello matches after roundtrip");

    ASSERT(store_i18n_get(s, "person_count+", "en", a, sizeof(a)) == 1, "orig plural");
    ASSERT(store_i18n_get(s2, "person_count+", "en", b, sizeof(b)) == 1, "roundtrip plural");
    ASSERT(strcmp(a, b) == 0, "plural matches after roundtrip");
    ASSERT(strcmp(a, "@COUNT people") == 0, "plural value preserved");

    /* Unknown language → 0 entries, no file left */
    const char *missing = "tmp/export_zz.i18n";
    remove(missing);
    int none = i18n_export_file(s2, missing, "zz");
    ASSERT(none == 0, "export unknown lang returns 0");
    ASSERT(access(missing, F_OK) != 0, "no file for unknown lang");

    remove(out);
    store_close(s);
    store_close(s2);
}

/* --- Layer 4: personal DB overrides (level 3) --- */

static void test_layer4_override_beats_packs(void) {
    log_debug("test_layer4_override_beats_packs...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    /* Pack row at level 0 (global) */
    ASSERT(store_i18n_add(s, "hello", "fr", "Bonjour") == 0, "pack hello");
    char out[256];
    ASSERT(store_i18n_get(s, "hello", "fr", out, sizeof(out)) == 1, "pack found");
    ASSERT(strcmp(out, "Bonjour") == 0, "pack value");

    /* Level-3 global override wins */
    ASSERT(store_i18n_set_override(s, "hello", "fr", "Salut perso", NULL) == 0,
           "set global override");
    ASSERT(store_i18n_get(s, "hello", "fr", out, sizeof(out)) == 1, "override found");
    ASSERT(strcmp(out, "Salut perso") == 0, "override beats pack");

    /* Empty output clears */
    ASSERT(store_i18n_set_override(s, "hello", "fr", "", NULL) == 0, "clear via empty");
    ASSERT(store_i18n_get(s, "hello", "fr", out, sizeof(out)) == 1, "pack back");
    ASSERT(strcmp(out, "Bonjour") == 0, "pack wins after clear");

    store_close(s);
}

static void test_layer4_per_app_scope(void) {
    log_debug("test_layer4_per_app_scope...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    /* App pack at level 0 for appA */
    ASSERT(store_i18n_add_scoped(s, "stop", "en", "Stop", "appA=1", 0) == 0,
           "appA pack stop");
    /* Global pack */
    ASSERT(store_i18n_add(s, "stop", "en", "Halt") == 0, "global stop");

    /* Per-app override for appA */
    ASSERT(store_i18n_set_override(s, "stop", "en", "Cease", "appA=1") == 0,
           "set appA override");
    char out[256];
    ASSERT(store_i18n_get_scoped(s, "stop", "en", "appA=1", out, sizeof(out)) == 1,
           "appA lookup");
    ASSERT(strcmp(out, "Cease") == 0, "appA override wins");

    /* appB unaffected — falls through to global */
    ASSERT(store_i18n_get_scoped(s, "stop", "en", "appB=2", out, sizeof(out)) == 1,
           "appB lookup");
    ASSERT(strcmp(out, "Halt") == 0, "appB sees global, not appA override");

    /* Clear appA override → pack wins again */
    ASSERT(store_i18n_clear_override(s, "stop", "en", "appA=1") == 0, "clear appA");
    ASSERT(store_i18n_get_scoped(s, "stop", "en", "appA=1", out, sizeof(out)) == 1,
           "appA after clear");
    ASSERT(strcmp(out, "Stop") == 0, "appA pack wins after clear");

    store_close(s);
}

static void test_layer4_import_does_not_clobber(void) {
    log_debug("test_layer4_import_does_not_clobber...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    /* Pack import level 0 */
    int n = i18n_import_file_scoped(s, fpath("test_basic.i18n"), "en",
                                    "testapp=imp", 0);
    ASSERT(n == 8, "imported pack");

    /* Interactive override on same key */
    ASSERT(store_i18n_set_override(s, "hello", "en", "Hi there", "testapp=imp") == 0,
           "set override");

    /* Reimport pack — level 3 must survive (different PK) */
    n = i18n_import_file_scoped(s, fpath("test_basic.i18n"), "en",
                                "testapp=imp", 0);
    ASSERT(n == 8, "reimported pack");
    char out[256];
    ASSERT(store_i18n_get_scoped(s, "hello", "en", "testapp=imp", out, sizeof(out)) == 1,
           "lookup after reimport");
    ASSERT(strcmp(out, "Hi there") == 0, "override survives reimport");

    store_close(s);
}

static void test_layer4_export_includes_override(void) {
    log_debug("test_layer4_export_includes_override...");
    facade_store_t *s = store_open(":memory:");
    ASSERT(s != NULL, "open in-memory store");

    ASSERT(store_i18n_add(s, "hello", "en", "Hello") == 0, "pack hello");
    ASSERT(store_i18n_set_override(s, "hello", "en", "Heyo", NULL) == 0,
           "global override");
    ASSERT(store_i18n_set_override(s, "only_ov", "en", "Mine", NULL) == 0,
           "override-only key");

    system("mkdir -p tmp");
    const char *out = "tmp/export_layer4.i18n";
    remove(out);
    int exported = i18n_export_file(s, out, "en");
    ASSERT(exported == 2, "exported both keys (override wins for hello)");

    FILE *f = fopen(out, "r");
    ASSERT(f != NULL, "export file exists");
    if (f) {
        char buf[4096];
        size_t got = fread(buf, 1, sizeof(buf) - 1, f);
        buf[got] = '\0';
        fclose(f);
        ASSERT(strstr(buf, "hello = Heyo") != NULL, "export has override value");
        ASSERT(strstr(buf, "hello = Hello") == NULL, "export lacks pack value");
        ASSERT(strstr(buf, "only_ov = Mine") != NULL, "export has override-only key");
    }
    remove(out);
    store_close(s);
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
    test_lookup_app_name_scope();
    test_translate_tree();
    test_security_blueprint_cannot_override_db();
    test_security_db_wins_over_blueprint();
    test_lang_from_filename();
    test_import_file_scoped();
    test_import_dir();
    test_import_app_sources();
    test_interpolate_pure();
    test_translate_tree_interpolate();
    test_plural_predicates();
    test_plural_lookup();
    test_plural_tree_auto_count();
    test_export_roundtrip();
    test_layer4_override_beats_packs();
    test_layer4_per_app_scope();
    test_layer4_import_does_not_clobber();
    test_layer4_export_includes_override();

    log_info("i18n tests: %d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
