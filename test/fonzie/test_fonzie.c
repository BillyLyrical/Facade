/* test_fonzie.c */
/* Verify fonzie.blueprint parses and expands through the multi-pass pipeline */

#define _POSIX_C_SOURCE 200809L
#include "../../facade/src/facaded/parse/parser.h"
#include "../../facade/src/facaded/parse/opcodes.h"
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

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(len + 1);
    if (buf) {
        fread(buf, 1, len, f);
        buf[len] = '\0';
    }
    fclose(f);
    return buf;
}

int main(void) {
    log_info("=== test_fonzie ===");

    char *src = read_file("fonzie.blueprint");
    ASSERT(src != NULL, "read fonzie.blueprint");
    if (!src) return 1;

    /* Pass 1: Parse */
    const char *err;
    int line, col;
    FacadeTree *tree = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(tree != NULL, "parse fonzie.blueprint");
    if (!tree) {
        log_error("  parse error: %s at %d:%d", err, line, col);
        free(src);
        return 1;
    }
    log_info("parse: %u nodes, %u props, %u children",
             tree->node_count, tree->prop_count, tree->child_count);

    /* Pass 2: Macro Expand */
    FacadeTree *expanded = facade_expand_macros(tree, &err, &line, &col);
    ASSERT(expanded != NULL, "expand macros in fonzie.blueprint");
    if (!expanded) {
        log_error("  expand error: %s at %d:%d", err, line, col);
        facade_tree_free(tree);
        free(src);
        return 1;
    }
    log_info("expand: %u nodes, %u props, %u children",
             expanded->node_count, expanded->prop_count, expanded->child_count);

    /* Count widgets by type */
    int labels = 0, buttons = 0, boxes = 0, unresolved = 0;
    for (uint32_t i = 0; i < expanded->node_count; i++) {
        switch (expanded->nodes[i].opcode) {
        case WIDGET_LABEL: labels++; break;
        case WIDGET_BUTTON: buttons++; break;
        case WIDGET_BOX: boxes++; break;
        case WIDGET_UNRESOLVED: unresolved++; break;
        default: break;
        }
    }
    log_info("widgets: %d labels, %d buttons, %d boxes", labels, buttons, boxes);
    ASSERT(unresolved == 0, "no unresolved widgets remain after expansion");
    ASSERT(labels > 9, "more than 9 labels (9 FontRow labels + others)");
    ASSERT(buttons >= 9, "at least 9 buttons (9 FontRow buttons)");

    /* Verify specific expanded values */
    int found_sans = 0, found_mono = 0;
    for (uint32_t i = 0; i < expanded->node_count; i++) {
        if (expanded->nodes[i].opcode != WIDGET_LABEL) continue;
        for (uint32_t p = 0; p < expanded->prop_count; p++) {
            if (expanded->props[p].node_idx != i) continue;
            if (expanded->props[p].opcode != PROP_TEXT) continue;
            if (expanded->props[p].val.type != FACADE_VAL_STRING) continue;
            const char *s = expanded->props[p].val.as.s;
            if (!s) continue;
            if (s[0] == '@') {
                /* @key references should pass through as-is */
                if (strcmp(s, "@sans_desc") == 0) found_sans = 1;
                if (strcmp(s, "@mono_desc") == 0) found_mono = 1;
            }
        }
    }
    ASSERT(found_sans, "@sans_desc translation key preserved");
    ASSERT(found_mono, "@mono_desc translation key preserved");

    facade_tree_free(expanded);
    free(src);

    log_info("%d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
