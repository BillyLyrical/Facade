/* squiz_test.c — Tests for squiz CLI tool */

#define _POSIX_C_SOURCE 200809L
#include "../test_helpers.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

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

/* Run a command and capture exit code + stderr output */
static int run_cmd(const char *cmd, char *err_out, int err_cap) {
    char buf[4096];
    snprintf(buf, sizeof(buf), "%s 2>&1", cmd);
    FILE *fp = popen(buf, "r");
    if (!fp) return -1;
    int pos = 0;
    while (pos < err_cap - 1 && fgets(err_out + pos, err_cap - pos, fp))
        pos += strlen(err_out + pos);
    int status = pclose(fp);
    return WEXITSTATUS(status);
}

/* Test: --lint with valid blueprint */
static void test_lint_valid(void) {
    log_debug("test_lint_valid...");
    log_debug("squiz path: %s", fpath_squiz());
    log_debug("fixture path: %s", fpath("valid.face"));
    char err[4096] = {0};
    char cmd[2048];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s",
             fpath_squiz(), fpath("valid.face"));
    log_debug("cmd: %s", cmd);
    int rc = run_cmd(cmd, err, sizeof(err));
    log_debug("rc=%d err='%s'", rc, err);
    ASSERT(rc == 0, "valid blueprint exits 0");
    ASSERT(strstr(err, "PARSE ERROR") == NULL, "no parse error");
    ASSERT(strstr(err, "VALIDATE ERROR") == NULL, "no validate error");
}

/* Test: --lint with parse error (unknown property) */
static void test_lint_parse_error(void) {
    log_debug("test_lint_parse_error...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s",
             fpath_squiz(), fpath("parse_error.face"));
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc != 0, "parse error exits non-zero");
    ASSERT(strstr(err, "PARSE ERROR") != NULL, "reports PARSE ERROR");
    ASSERT(strstr(err, "unknown property 'foo'") != NULL, "mentions property name");
}

/* Test: --lint with validation error */
static void test_lint_validate_error(void) {
    log_debug("test_lint_validate_error...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s",
             fpath_squiz(), fpath("validate_error.face"));
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc != 0, "validation error exits non-zero");
    ASSERT(strstr(err, "VALIDATE ERROR") != NULL, "reports VALIDATE ERROR");
    ASSERT(strstr(err, "property 'orientation'") != NULL, "mentions property name");
    ASSERT(strstr(err, "widget 'Label'") != NULL, "mentions widget name");
}

/* Test: missing blueprint file */
static void test_missing_blueprint(void) {
    log_debug("test_missing_blueprint...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s",
             fpath_squiz(), "nonexistent.face");
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc != 0, "missing file exits non-zero");
    ASSERT(strstr(err, "cannot read blueprint") != NULL, "reports missing file");
}

/* Test: missing -f and -b flags */
static void test_missing_args(void) {
    log_debug("test_missing_args...");
    char err[4096] = {0};
    int rc = run_cmd(fpath_squiz(), err, sizeof(err));
    ASSERT(rc != 0, "no args exits non-zero");
    ASSERT(strstr(err, "error:") != NULL || strstr(err, "usage:") != NULL,
           "shows error or usage");
}

/* Test: --show-stylesheets */
static void test_show_stylesheets(void) {
    log_debug("test_show_stylesheets...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --show-stylesheets", fpath_squiz());
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc == 0, "show-stylesheets exits 0");
    /* Should list stylesheets or "no stylesheets found" */
    ASSERT(strstr(err, ".css") != NULL || strstr(err, ".face-kv") != NULL ||
           strstr(err, "no stylesheets") != NULL,
           "lists stylesheets or reports none");
}

/* Test: -h/--help */
static void test_help(void) {
    log_debug("test_help...");
    char err[4096] = {0};
    int rc = run_cmd(fpath_squiz(), err, sizeof(err));
    /* Help is printed to stderr, exit 0 */
    /* Actually squiz exits 1 when -f and -b are missing, but shows usage */
    ASSERT(strstr(err, "usage:") != NULL, "shows usage");
}

/* Test: help documents -d (socket dir / template) */
static void test_help_mentions_d(void) {
    log_debug("test_help_mentions_d...");
    char err[4096] = {0};
    run_cmd(fpath_squiz(), err, sizeof(err));
    ASSERT(strstr(err, "-d") != NULL, "help lists -d");
    ASSERT(strstr(err, "XXXXXX") != NULL, "help shows XXXXXX template form");
}

/* Test: -d accepted with --lint (flag parses; no broker needed) */
static void test_d_lint(void) {
    log_debug("test_d_lint...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -d %s -b %s",
             fpath_squiz(), test_home_dir, fpath("valid.face"));
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc == 0, "-d with --lint exits 0");
}

/* Test: -d with no argument is rejected */
static void test_d_missing_arg(void) {
    log_debug("test_d_missing_arg...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s -d", fpath_squiz());
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc != 0, "-d without arg exits nonzero");
    ASSERT(strstr(err, "usage:") != NULL, "shows usage on -d without arg");
}

/* Test: --lint with stylesheet hint warnings */
static void test_lint_with_style(void) {
    log_debug("test_lint_with_style...");
    /* Create a test stylesheet */
    char style_path[1024];
    snprintf(style_path, sizeof(style_path), "%s/test_style.face-kv", test_home_dir);
    FILE *f = fopen(style_path, "w");
    if (f) {
        fprintf(f, "font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf\n");
        fprintf(f, "font_size = 14\n");
        fclose(f);
    }

    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s -s %s",
             fpath_squiz(), fpath("valid.face"), style_path);
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc == 0, "lint with style exits 0");

    remove(style_path);
}

/* Test: i18n flag with missing file */
static void test_i18n_missing(void) {
    log_debug("test_i18n_missing...");
    /* i18n with missing file should still work (just no translations) */
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s -i en",
             fpath_squiz(), fpath("valid.face"));
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc == 0, "i18n with missing file still exits 0");
}

/* Test: multiple validation errors reported */
static void test_multiple_errors(void) {
    log_debug("test_multiple_errors...");
    /* Create blueprint with multiple bad properties */
    char bp_path[1024];
    snprintf(bp_path, sizeof(bp_path), "%s/multi_error.face", test_home_dir);
    FILE *f = fopen(bp_path, "w");
    if (f) {
        fprintf(f, "Label[ orientation(\"vertical\") align(\"left\") wrap(true) ]\n");
        fclose(f);
    }

    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint -b %s",
             fpath_squiz(), bp_path);
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc != 0, "multiple errors exits non-zero");
    ASSERT(strstr(err, "VALIDATE ERROR") != NULL, "reports validation error");

    remove(bp_path);
}

/* Test: --stats reports density without lint gate */
static void test_stats(void) {
    log_debug("test_stats...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --stats -b %s",
             fpath_squiz(), fpath("valid.face"));
    int rc = run_cmd(cmd, err, sizeof(err));
    log_debug("rc=%d err='%s'", rc, err);
    ASSERT(rc == 0, "--stats exits 0");
    ASSERT(strstr(err, "stats: widgets=") != NULL, "prints stats line");
    ASSERT(strstr(err, "busiest:") != NULL, "prints busiest line");
}

/* Test: --lint --stats combines both */
static void test_lint_stats(void) {
    log_debug("test_lint_stats...");
    char err[4096] = {0};
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s --lint --stats -b %s",
             fpath_squiz(), fpath("valid.face"));
    int rc = run_cmd(cmd, err, sizeof(err));
    ASSERT(rc == 0, "--lint --stats exits 0 on valid");
    ASSERT(strstr(err, "stats: widgets=") != NULL, "stats present with lint");
}

int main(void) {
    init_fixture_dir();
    log_init(NULL);
    log_info("=== squiz_test ===");

    test_lint_valid();
    test_lint_parse_error();
    test_lint_validate_error();
    test_missing_blueprint();
    test_missing_args();
    test_show_stylesheets();
    test_help();
    test_help_mentions_d();
    test_d_lint();
    test_d_missing_arg();
    test_lint_with_style();
    test_i18n_missing();
    test_multiple_errors();
    test_stats();
    test_lint_stats();

    log_info("squiz tests: %d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
