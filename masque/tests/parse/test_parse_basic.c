/* test_parse_basic.c */
/* Basic parsing tests: simple widgets, nesting, properties */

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
    printf("test_simple...\n");
    char *src = read_file("fixtures/simple.masque");
    ASSERT(src != NULL, "read simple.masque");

    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse simple.masque");
    if (!t) { free(src); return; }

    ASSERT(t->node_count == 2, "2 nodes (Window + Label)");
    ASSERT(t->prop_count == 4, "4 properties");

    MasqueNode *win = &t->nodes[t->root_idx];
    ASSERT(win->opcode == 3, "Window opcode = 3");
    ASSERT(win->prop_count == 3, "Window has 3 props");
    ASSERT(win->child_count == 1, "Window has 1 child");

    MasqueNode *label = &t->nodes[t->children[win->child_start]];
    ASSERT(label->opcode == 6, "Label opcode = 6");
    ASSERT(label->prop_count == 1, "Label has 1 prop");

    masque_tree_free(t);
    free(src);
}

static void test_nested(void) {
    printf("test_nested...\n");
    char *src = read_file("fixtures/nested.masque");
    ASSERT(src != NULL, "read nested.masque");

    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse nested.masque");
    if (!t) { free(src); return; }

    ASSERT(t->node_count == 8, "8 nodes");
    ASSERT(t->prop_count == 12, "12 properties");

    MasqueNode *win = &t->nodes[t->root_idx];
    ASSERT(win->opcode == 3, "Window opcode = 3");
    ASSERT(win->child_count == 1, "Window has 1 child (Box)");

    MasqueNode *box = &t->nodes[t->children[win->child_start]];
    ASSERT(box->opcode == 5, "Box opcode = 5");
    ASSERT(box->child_count == 4, "Box has 4 children");

    masque_tree_free(t);
    free(src);
}

static void test_comments(void) {
    printf("test_comments...\n");
    char *src = read_file("fixtures/comments.masque");
    ASSERT(src != NULL, "read comments.masque");

    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse comments.masque");
    if (!t) { free(src); return; }

    ASSERT(t->node_count == 1, "1 node (comments stripped)");
    ASSERT(t->prop_count == 3, "3 properties");

    masque_tree_free(t);
    free(src);
}

static void test_negative_values(void) {
    printf("test_negative_values...\n");
    char *src = read_file("fixtures/negative.masque");
    ASSERT(src != NULL, "read negative.masque");

    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse negative.masque");
    if (!t) { free(src); return; }

    MasqueNode *win = &t->nodes[t->root_idx];
    ASSERT(win->prop_count == 4, "Window has 4 props");

    /* width = -100 */
    MasqueProperty *p = &t->props[win->prop_start + 1];
    ASSERT(p->val.type == MASQUE_VAL_INT, "width is int");
    ASSERT(p->val.as.i == -100, "width = -100");

    /* height = -200 */
    p = &t->props[win->prop_start + 2];
    ASSERT(p->val.type == MASQUE_VAL_INT, "height is int");
    ASSERT(p->val.as.i == -200, "height = -200");

    /* value = -3.14 */
    p = &t->props[win->prop_start + 3];
    ASSERT(p->val.type == MASQUE_VAL_FLOAT, "value is float");
    ASSERT(p->val.as.f < -3.0, "value < -3.0");

    masque_tree_free(t);
    free(src);
}

static void test_multiple_top_level(void) {
    printf("test_multiple_top_level...\n");
    const char *src = "Window[ title(\"A\") ] Window[ title(\"B\") ]";
    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse two top-level widgets");
    if (!t) return;

    ASSERT(t->node_count == 2, "2 nodes");
    MasqueNode *root = &t->nodes[t->root_idx];
    ASSERT(root->child_count == 1, "root has 1 sibling");

    masque_tree_free(t);
}

static void test_empty_widget(void) {
    printf("test_empty_widget...\n");
    const char *src = "Window[]";
    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse empty Window");
    if (!t) return;

    ASSERT(t->node_count == 1, "1 node");
    ASSERT(t->prop_count == 0, "0 properties");

    masque_tree_free(t);
}

static void test_line_col_tracking(void) {
    printf("test_line_col_tracking...\n");
    const char *src = "Window[\n  title(\"A\")\n  Label[ text(\"B\") ]\n]";
    const char *err;
    int line, col;
    MasqueTree *t = masque_parse(src, &err, &line, &col);
    ASSERT(t != NULL, "parse with line tracking");
    if (!t) return;

    MasqueNode *win = &t->nodes[t->root_idx];
    ASSERT(win->line == 1, "Window at line 1");
    ASSERT(win->col == 1, "Window at col 1");

    MasqueNode *label = &t->nodes[t->children[win->child_start]];
    ASSERT(label->line == 3, "Label at line 3");

    masque_tree_free(t);
}

int main(void) {
    printf("=== test_parse_basic ===\n");
    test_simple();
    test_nested();
    test_comments();
    test_negative_values();
    test_multiple_top_level();
    test_empty_widget();
    test_line_col_tracking();
    printf("\n%d/%d passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
