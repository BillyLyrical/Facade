/* test_lint.c */
/* Linter rules L0-L6: verify warnings fire (and don't) on crafted blueprints */

#include "../test_helpers.h"
#include "../../facade/src/broker/parse/parser.h"
#include "../../facade/src/broker/parse/lint.h"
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

/* Parse + lint; returns warning count. Caller frees tree via returned ptr if needed. */
static int lint_count(const char *src, FacadeTree **out_tree) {
    const char *err = NULL;
    int line = 0, col = 0;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    if (!t) return -1;
    FacadeErrorList warnings = facade_lint(t, src);
    int n = (int)warnings.count;
    facade_error_free(warnings);
    if (out_tree) *out_tree = t;
    else facade_tree_free(t);
    return n;
}

/* Check that at least one warning contains the given substring */
static int lint_has(const char *src, const char *substr) {
    const char *err = NULL;
    int line = 0, col = 0;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    if (!t) return 0;
    FacadeErrorList warnings = facade_lint(t, src);
    int found = 0;
    for (uint32_t i = 0; i < warnings.count; i++) {
        if (warnings.errors[i].msg && strstr(warnings.errors[i].msg, substr)) {
            found = 1;
            break;
        }
    }
    facade_error_free(warnings);
    facade_tree_free(t);
    return found;
}

static void test_l0_eq_outside_string(void) {
    log_debug("test_l0_eq_outside_string...");
    /* = outside quotes should warn */
    const char *src = "App[\n    Window[\n        title(\"t\")\n    ]\n]\n= stray\n";
    ASSERT(lint_has(src, "'=' found"), "L0 fires on = outside strings");
}

static void test_l0_eq_inside_string(void) {
    log_debug("test_l0_eq_inside_string...");
    /* = inside a quoted string is data, not syntax — no warning */
    const char *src = "App[\n    Window[\n        title(\"a = b\")\n        Label[ text(Var[ bind(\"x\") default(\"key = value\") ]) ]\n    ]\n]\n";
    ASSERT(!lint_has(src, "'=' found"), "L0 skips = inside strings");
}

static void test_l1_deep_nesting(void) {
    log_debug("test_l1_deep_nesting...");
    /* 10 levels of Box nesting → depth > 8 warning */
    const char *src =
        "App[\n"
        "  Window[\n"
        "    Box[ Box[ Box[ Box[ Box[ Box[ Box[ Box[ Box[ Label[ text(\"d\") ] ] ] ] ] ] ] ] ] ]\n"
        "  ]\n"
        "]";
    ASSERT(lint_has(src, "deep nesting"), "L1 fires on depth > 8");
}

static void test_l2_removed_dense_ok(void) {
    log_debug("test_l2_removed_dense_ok...");
    /* Dense GUIs are allowed — no many-children warning (L2 removed). */
    char buf[512];
    const size_t cap = sizeof(buf);
    size_t off = 0;
    int n = snprintf(buf + off, cap - off, "App[\n  Window[\n    Box[\n");
    int ok = (n >= 0 && (size_t)n < cap - off);
    if (ok) off += (size_t)n;
    for (int i = 0; ok && i < 17; i++) {
        n = snprintf(buf + off, cap - off, "      Label[ text(\"%d\") ]\n", i);
        if (n < 0 || (size_t)n >= cap - off) {
            ok = 0;
            break;
        }
        off += (size_t)n;
    }
    if (ok) {
        n = snprintf(buf + off, cap - off, "    ]\n  ]\n]");
        if (n < 0 || (size_t)n >= cap - off)
            ok = 0;
    }
    ASSERT(ok, "dense blueprint fits in buffer");
    ASSERT(ok && !lint_has(buf, "many children"), "no many-children warning (L2 removed)");
}

static void test_l3_interactive_no_tooltip(void) {
    log_debug("test_l3_interactive_no_tooltip...");
    const char *src = "App[\n  Window[\n    Button[ text(\"x\") onclick(\"go\") ]\n  ]\n]";
    ASSERT(lint_has(src, "missing tooltip"), "L3 fires on button without tooltip");

    const char *ok = "App[\n  Window[\n    Button[ text(\"x\") onclick(\"go\") tooltip(\"t\") ]\n  ]\n]";
    ASSERT(!lint_has(ok, "missing tooltip"), "L3 silent when tooltip present");
}

static void test_l4_image_no_alt(void) {
    log_debug("test_l4_image_no_alt...");
    const char *src = "App[\n  Window[\n    Image[ uri(\"/tmp/x.png\") ]\n  ]\n]";
    ASSERT(lint_has(src, "missing alt_text"), "L4 fires on image without alt_text");

    const char *ok = "App[\n  Window[\n    Image[ uri(\"/tmp/x.png\") alt_text(\"pic\") ]\n  ]\n]";
    ASSERT(!lint_has(ok, "missing alt_text"), "L4 silent when alt_text present");
}

static void test_l5_at_ref_undefined(void) {
    log_debug("test_l5_at_ref_undefined...");
    const char *src = "App[\n  Window[\n    Label[ text(@no_such_key) ]\n  ]\n]";
    ASSERT(lint_has(src, "referenced but not defined"), "L5 fires on undefined @key");
}

static void test_l6_translate_unused(void) {
    log_debug("test_l6_translate_unused...");
    const char *src =
        "App[\n"
        "  Window[\n"
        "    Translate[ @orphan(\"nobody uses me\") ]\n"
        "    Label[ text(@used_key) ]\n"
        "  ]\n"
        "]";
    /* @used_key is referenced but not defined → L5 also fires; we only check L6 */
    ASSERT(lint_has(src, "defined but never referenced"), "L6 fires on unused Translate key");
}

static void test_clean_blueprint(void) {
    log_debug("test_clean_blueprint...");
    /* A well-formed blueprint with tooltips + alt_text should produce zero warnings */
    const char *src =
        "App[\n"
        "  Window[\n"
        "    title(\"clean\")\n"
        "    Button[ text(\"go\") onclick(\"run\") tooltip(\"press me\") ]\n"
        "    Image[ uri(\"/tmp/x.png\") alt_text(\"a picture\") ]\n"
        "  ]\n"
        "]";
    int n = lint_count(src, NULL);
    ASSERT(n == 0, "clean blueprint produces no warnings");
}

int main(void) {
    log_init(NULL);

    test_l0_eq_outside_string();
    test_l0_eq_inside_string();
    test_l1_deep_nesting();
    test_l2_removed_dense_ok();
    test_l3_interactive_no_tooltip();
    test_l4_image_no_alt();
    test_l5_at_ref_undefined();
    test_l6_translate_unused();
    test_clean_blueprint();

    printf("lint: %d/%d passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}