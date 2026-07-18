/* test_parse_basic.c */
/* Basic parsing tests: simple widgets, nesting, properties */

#include "../test_helpers.h"
#include "../../facade/src/facaded/parse/parser.h"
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

static FacadeNode *first_child_of_root(const FacadeTree *t) {
    FacadeNode *app = &t->nodes[t->root_idx];
    return &t->nodes[t->children[app->child_start]];
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(len + 1);
    if (!buf) { fclose(f); return NULL; }
    fread(buf, 1, len, f);
    buf[len] = '\0';
    fclose(f);
    return buf;
}

static void test_simple(void) {
    log_debug("test_simple...");
    char *src = read_file(fpath("simple.facade"));
    ASSERT(src != NULL, "read simple.facade");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse simple.facade");
    if (!t) { free(src); return; }

    ASSERT(t->node_count == 3, "3 nodes (App + Window + Label)");
    ASSERT(t->prop_count == 4, "4 properties");

    FacadeNode *win = first_child_of_root(t);
    ASSERT(win->opcode == 3, "Window opcode = 3");
    ASSERT(win->prop_count == 3, "Window has 3 props");
    ASSERT(win->child_count == 1, "Window has 1 child");

    FacadeNode *label = &t->nodes[t->children[win->child_start]];
    ASSERT(label->opcode == 6, "Label opcode = 6");
    ASSERT(label->prop_count == 1, "Label has 1 prop");

    facade_tree_free(t);
    free(src);
}

static void test_nested(void) {
    log_debug("test_nested...");
    char *src = read_file(fpath("nested.facade"));
    ASSERT(src != NULL, "read nested.facade");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse nested.facade");
    if (!t) { free(src); return; }

    ASSERT(t->node_count == 9, "9 nodes");
    ASSERT(t->prop_count == 12, "12 properties");

    FacadeNode *win = first_child_of_root(t);
    ASSERT(win->opcode == 3, "Window opcode = 3");
    ASSERT(win->child_count == 1, "Window has 1 child (Box)");

    FacadeNode *box = &t->nodes[t->children[win->child_start]];
    ASSERT(box->opcode == 5, "Box opcode = 5");
    ASSERT(box->child_count == 4, "Box has 4 children");

    facade_tree_free(t);
    free(src);
}

static void test_comments(void) {
    log_debug("test_comments...");
    char *src = read_file(fpath("comments.facade"));
    ASSERT(src != NULL, "read comments.facade");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse comments.facade");
    if (!t) { free(src); return; }

    ASSERT(t->node_count == 2, "2 nodes (App + Window)");
    ASSERT(t->prop_count == 3, "3 properties");

    facade_tree_free(t);
    free(src);
}

static void test_negative_values(void) {
    log_debug("test_negative_values...");
    char *src = read_file(fpath("negative.facade"));
    ASSERT(src != NULL, "read negative.facade");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse negative.facade");
    if (!t) { free(src); return; }

    FacadeNode *win = first_child_of_root(t);
    ASSERT(win->prop_count == 4, "Window has 4 props");

    /* width = -100 */
    FacadeProperty *p = &t->props[win->prop_start + 1];
    ASSERT(p->val.type == FACADE_VAL_INT, "width is int");
    ASSERT(p->val.as.i == -100, "width = -100");

    /* height = -200 */
    p = &t->props[win->prop_start + 2];
    ASSERT(p->val.type == FACADE_VAL_INT, "height is int");
    ASSERT(p->val.as.i == -200, "height = -200");

    /* value = -3.14 */
    p = &t->props[win->prop_start + 3];
    ASSERT(p->val.type == FACADE_VAL_FLOAT, "value is float");
    ASSERT(p->val.as.f < -3.0, "value < -3.0");

    facade_tree_free(t);
    free(src);
}

static void test_multiple_top_level(void) {
    log_debug("test_multiple_top_level...");
    const char *src = "Window[ title(\"A\") ] Window[ title(\"B\") ]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse two top-level widgets");
    if (!t) return;

    ASSERT(t->node_count == 3, "3 nodes (App + 2 Windows)");
    FacadeNode *root = &t->nodes[t->root_idx];
    ASSERT(root->opcode == 2, "root is App");
    ASSERT(root->child_count == 2, "App has 2 children");

    facade_tree_free(t);
}

static void test_empty_widget(void) {
    log_debug("test_empty_widget...");
    const char *src = "Window[]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse empty Window");
    if (!t) return;

    ASSERT(t->node_count == 2, "2 nodes (App + Window)");
    ASSERT(t->prop_count == 0, "0 properties");

    facade_tree_free(t);
}

static void test_line_col_tracking(void) {
    log_debug("test_line_col_tracking...");
    const char *src = "Window[\n  title(\"A\")\n  Label[ text(\"B\") ]\n]";
    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse with line tracking");
    if (!t) return;

    FacadeNode *win = first_child_of_root(t);
    ASSERT(win->line == 1, "Window at line 1");
    ASSERT(win->col == 1, "Window at col 1");

    FacadeNode *label = &t->nodes[t->children[win->child_start]];
    ASSERT(label->line == 3, "Label at line 3");

    facade_tree_free(t);
}

int main(void) {
    log_init(NULL);
    init_fixture_dir();
    log_info("=== test_parse_basic ===");
    test_simple();
    test_nested();
    test_comments();
    test_negative_values();
    test_multiple_top_level();
    test_empty_widget();
    test_line_col_tracking();
    log_info("%d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
