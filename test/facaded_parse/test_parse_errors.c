/* test_parse_errors.c */
/* Error handling tests: syntax errors, unknown widgets, bad properties */

#include "../test_helpers.h"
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

static FacadeTree *try_parse(const char *src, const char **err, int *line, int *col) {
    return facade_parse(src, NULL, err, line, col);
}

static void test_unknown_widget(void) {
    log_debug("test_unknown_widget...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("Bogus[ text(\"hi\") ]", &err, &line, &col);
    ASSERT(t != NULL, "parse succeeds (unknown widget → unresolved)");
    if (t) {
        /* Parse produces WIDGET_UNRESOLVED; expansion should catch it */
        FacadeTree *expanded = facade_expand_macros(t, &err, &line, &col);
        ASSERT(expanded == NULL, "expand fails on unknown widget");
        ASSERT(err != NULL, "error message set");
        facade_tree_free(t);
    }
}

static void test_unknown_property(void) {
    log_debug("test_unknown_property...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("Window[ bogusprop(\"hi\") ]", &err, &line, &col);
    ASSERT(t == NULL, "reject unknown property");
    ASSERT(err != NULL, "error message set");
    /* Parser includes the name: "unknown property 'bogusprop'" */
    if (err) ASSERT(strncmp(err, "unknown property", 16) == 0, "error is 'unknown property...'");
}

static void test_unterminated_widget(void) {
    log_debug("test_unterminated_widget...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("Window[ title(\"hi\")", &err, &line, &col);
    ASSERT(t == NULL, "reject unterminated widget");
    ASSERT(err != NULL, "error message set");
}

static void test_unterminated_string(void) {
    log_debug("test_unterminated_string...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("Window[ title(\"hi) ]", &err, &line, &col);
    ASSERT(t == NULL, "reject unterminated string");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "unterminated string") == 0, "error is 'unterminated string'");
}

static void test_missing_bracket(void) {
    log_debug("test_missing_bracket...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("Window title(\"hi\")", &err, &line, &col);
    ASSERT(t == NULL, "reject missing bracket");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "expected '[' after widget name") == 0, "error mentions '['");
}

static void test_missing_paren(void) {
    log_debug("test_missing_paren...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("Window[ title \"hi\" ]", &err, &line, &col);
    ASSERT(t == NULL, "reject missing paren");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "expected '(' after property name") == 0, "error mentions '('");
}

static void test_lowercase_widget(void) {
    log_debug("test_lowercase_widget...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("window[ title(\"hi\") ]", &err, &line, &col);
    ASSERT(t == NULL, "reject lowercase widget name");
    ASSERT(err != NULL, "error message set");
}

static void test_empty_input(void) {
    log_debug("test_empty_input...");
    const char *err;
    int line, col;
    FacadeTree *t = try_parse("", &err, &line, &col);
    ASSERT(t == NULL, "reject empty input");
}

static void test_error_line_col(void) {
    log_debug("test_error_line_col...");
    const char *src = "Window[\n  title(\"hi\")\n  bogus(\"x\")\n]";
    const char *err;
    int line, col;
    FacadeTree *t = try_parse(src, &err, &line, &col);
    ASSERT(t == NULL, "reject bad property");
    ASSERT(line == 3, "error at line 3");
    ASSERT(col == 8, "error at col 8 (after reading 'bogus(')");
}

static void test_property_not_allowed(void) {
    log_debug("test_property_not_allowed...");
    char *src = "Label[ orientation(\"vertical\") text(\"hi\") ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse succeeds (validation is separate)");
    if (t) {
        FacadeErrorList errs = facade_validate(t);
        ASSERT(errs.count == 1, "1 validation error");
        if (errs.count > 0) {
            ASSERT(errs.errors[0].line == 1, "error at line 1");
        }
        facade_error_free(errs);
        facade_tree_free(t);
    }
}

int main(void) {
    log_init(NULL);
    init_fixture_dir();
    log_info("=== test_parse_errors ===");
    test_unknown_widget();
    test_unknown_property();
    test_unterminated_widget();
    test_unterminated_string();
    test_missing_bracket();
    test_missing_paren();
    test_lowercase_widget();
    test_empty_input();
    test_error_line_col();
    test_property_not_allowed();
    log_info("%d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
