/* test_parse_errors.c */
/* Error handling tests: syntax errors, unknown widgets, bad properties */

#include "../../src/parse/parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg) do { \
    tests_run++; \
    if (!(expr)) { \
        fprintf(stderr, "  FAIL: %s (line %d)\n", msg, __LINE__); \
    } else { \
        tests_passed++; \
    } \
} while(0)

static MasqueTree *try_parse(const char *src, const char **err, int *line, int *col) {
    return masque_parse(src, err, line, col);
}

static void test_unknown_widget(void) {
    printf("test_unknown_widget...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("Bogus[ text(\"hi\") ]", &err, &line, &col);
    ASSERT(t == NULL, "reject unknown widget");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "unknown widget") == 0, "error is 'unknown widget'");
}

static void test_unknown_property(void) {
    printf("test_unknown_property...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("Window[ bogusprop(\"hi\") ]", &err, &line, &col);
    ASSERT(t == NULL, "reject unknown property");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "unknown property") == 0, "error is 'unknown property'");
}

static void test_unterminated_widget(void) {
    printf("test_unterminated_widget...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("Window[ title(\"hi\")", &err, &line, &col);
    ASSERT(t == NULL, "reject unterminated widget");
    ASSERT(err != NULL, "error message set");
}

static void test_unterminated_string(void) {
    printf("test_unterminated_string...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("Window[ title(\"hi) ]", &err, &line, &col);
    ASSERT(t == NULL, "reject unterminated string");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "unterminated string") == 0, "error is 'unterminated string'");
}

static void test_missing_bracket(void) {
    printf("test_missing_bracket...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("Window title(\"hi\")", &err, &line, &col);
    ASSERT(t == NULL, "reject missing bracket");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "expected '[' after widget name") == 0, "error mentions '['");
}

static void test_missing_paren(void) {
    printf("test_missing_paren...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("Window[ title \"hi\" ]", &err, &line, &col);
    ASSERT(t == NULL, "reject missing paren");
    ASSERT(err != NULL, "error message set");
    if (err) ASSERT(strcmp(err, "expected '(' after property name") == 0, "error mentions '('");
}

static void test_lowercase_widget(void) {
    printf("test_lowercase_widget...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("window[ title(\"hi\") ]", &err, &line, &col);
    ASSERT(t == NULL, "reject lowercase widget name");
    ASSERT(err != NULL, "error message set");
}

static void test_empty_input(void) {
    printf("test_empty_input...\n");
    const char *err;
    int line, col;
    MasqueTree *t = try_parse("", &err, &line, &col);
    ASSERT(t == NULL, "reject empty input");
}

static void test_error_line_col(void) {
    printf("test_error_line_col...\n");
    const char *src = "Window[\n  title(\"hi\")\n  bogus(\"x\")\n]";
    const char *err;
    int line, col;
    MasqueTree *t = try_parse(src, &err, &line, &col);
    ASSERT(t == NULL, "reject bad property");
    ASSERT(line == 3, "error at line 3");
    ASSERT(col == 8, "error at col 8 (after reading 'bogus(')");
}

static void test_property_not_allowed(void) {
    printf("test_property_not_allowed...\n");
    char *src = "Label[ orientation(\"vertical\") text(\"hi\") ]";
    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse succeeds (validation is separate)");
    if (t) {
        MasqueErrorList errs = masque_validate(t);
        ASSERT(errs.count == 1, "1 validation error");
        if (errs.count > 0) {
            ASSERT(errs.errors[0].line == 1, "error at line 1");
        }
        masque_error_free(errs);
        masque_tree_free(t);
    }
}

int main(void) {
    printf("=== test_parse_errors ===\n");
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
    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
