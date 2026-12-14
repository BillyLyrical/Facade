/* test_parse_translate.c */
/* Tests for Translate block parsing and @key replacement */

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

static void test_translate_parse(void) {
    log_debug("test_translate_parse...");
    char *src = read_file(fpath("translate.face"));
    ASSERT(src != NULL, "read translate.face");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse translate.face");
    if (!t) { free(src); return; }

    /* App(1) + Blueprint(1) + Window(1) + Label(1) + Button(1) + Translate(1) = 6 nodes */
    ASSERT(t->node_count == 6, "6 nodes");

    /* Find the Translate node (opcode -3) */
    int found_translate = 0;
    for (uint32_t i = 0; i < t->node_count; i++) {
        if (t->nodes[i].opcode == -3) {
            found_translate = 1;
            /* Should have 2 properties: @hello and @cancel */
            ASSERT(t->nodes[i].prop_count == 2, "Translate has 2 properties");

            /* Check that properties are compound strings "key\0value" */
            for (uint32_t j = 0; j < t->prop_count; j++) {
                FacadeProperty *p = &t->props[j];
                if (p->node_idx != i) continue;
                ASSERT(p->val.type == FACADE_VAL_STRING, "property is string");
                ASSERT(p->val.as.s != NULL, "property value not null");

                /* Verify compound format: key\0value */
                const char *key = p->val.as.s;
                const char *val = key + strlen(key) + 1;
                ASSERT(strlen(key) > 0, "key not empty");
                ASSERT(strlen(val) > 0, "value not empty");

                if (strcmp(key, "hello") == 0) {
                    ASSERT(strcmp(val, "Bonjour") == 0, "hello -> Bonjour");
                } else if (strcmp(key, "cancel") == 0) {
                    ASSERT(strcmp(val, "Annuler") == 0, "cancel -> Annuler");
                } else {
                    ASSERT(0, "unexpected translate key");
                }
            }
            break;
        }
    }
    ASSERT(found_translate, "found Translate node");

    facade_tree_free(t);
    free(src);
}

static void test_translate_replace(void) {
    log_debug("test_translate_replace...");
    char *src = read_file(fpath("translate.face"));
    ASSERT(src != NULL, "read translate.face");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse translate.face");
    if (!t) { free(src); return; }

    /* Unspecified language → source default; fr→en still resolves source block */
    FacadeTree *result = facade_translate(t, "fr", "en", NULL, NULL);
    ASSERT(result != NULL, "translate returns tree");

    int found_bonjour = 0;
    for (uint32_t i = 0; i < result->prop_count; i++) {
        FacadeProperty *p = &result->props[i];
        if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
        FacadeNode *node = &result->nodes[p->node_idx];
        if (node->opcode == 6 && strcmp(p->val.as.s, "Bonjour") == 0)
            found_bonjour = 1;
    }
    ASSERT(found_bonjour, "@hello resolved from unspecified (source) block");

    facade_tree_free(result);
    free(src);
}

/* Two Translate blocks tagged language("en") / language("fr") */
static void test_translate_language_blocks(void) {
    log_debug("test_translate_language_blocks...");
    char *src = read_file(fpath("translate_lang.face"));
    ASSERT(src != NULL, "read translate_lang.face");

    const char *err;
    int line, col;
    FacadeTree *t = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t != NULL, "parse translate_lang.face");
    if (!t) { free(src); return; }

    /* language prop is plain string; @keys are compound translate_key */
    int saw_lang = 0, saw_tkey = 0;
    for (uint32_t i = 0; i < t->prop_count; i++) {
        FacadeProperty *p = &t->props[i];
        if (p->opcode == PROP_LANGUAGE && p->val.as.s) saw_lang = 1;
        if (p->opcode == PROP_TRANSLATE_KEY && p->val.as.s) {
            const char *val = p->val.as.s + strlen(p->val.as.s) + 1;
            ASSERT(strlen(p->val.as.s) > 0 && strlen(val) > 0, "compound key/value");
            saw_tkey = 1;
        }
    }
    ASSERT(saw_lang, "language property present");
    ASSERT(saw_tkey, "translate_key properties present");

    /* en → fr: French block wins */
    FacadeTree *t1 = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t1 != NULL, "reparse for fr target");
    if (t1) {
        facade_translate(t1, "en", "fr", NULL, NULL);
        int hello = 0, cancel = 0, leftover = 0;
        for (uint32_t i = 0; i < t1->prop_count; i++) {
            FacadeProperty *p = &t1->props[i];
            if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
            FacadeNode *n = &t1->nodes[p->node_idx];
            if (n->opcode == WIDGET_TRANSLATE) continue;
            if (strcmp(p->val.as.s, "Bonjour") == 0) hello = 1;
            if (strcmp(p->val.as.s, "Annuler") == 0) cancel = 1;
            if (p->val.as.s[0] == '@') leftover = 1;
        }
        ASSERT(hello, "en→fr @hello = Bonjour");
        ASSERT(cancel, "en→fr @cancel = Annuler");
        ASSERT(!leftover, "en→fr no leftover @keys");
        facade_tree_free(t1);
    }

    /* en → en: English block wins */
    FacadeTree *t2 = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t2 != NULL, "reparse for en target");
    if (t2) {
        facade_translate(t2, "en", "en", NULL, NULL);
        int hello = 0, cancel = 0, leftover = 0;
        for (uint32_t i = 0; i < t2->prop_count; i++) {
            FacadeProperty *p = &t2->props[i];
            if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
            FacadeNode *n = &t2->nodes[p->node_idx];
            if (n->opcode == WIDGET_TRANSLATE) continue;
            if (strcmp(p->val.as.s, "Hello") == 0) hello = 1;
            if (strcmp(p->val.as.s, "Cancel") == 0) cancel = 1;
            if (p->val.as.s[0] == '@') leftover = 1;
        }
        ASSERT(hello, "en→en @hello = Hello");
        ASSERT(cancel, "en→en @cancel = Cancel");
        ASSERT(!leftover, "en→en no leftover @keys");
        facade_tree_free(t2);
    }

    /* en → de: no de block, no source fallback for fr-only… source en matches */
    FacadeTree *t3 = facade_parse(src, NULL, &err, &line, &col);
    ASSERT(t3 != NULL, "reparse for de target");
    if (t3) {
        facade_translate(t3, "en", "de", NULL, NULL);
        int hello = 0;
        for (uint32_t i = 0; i < t3->prop_count; i++) {
            FacadeProperty *p = &t3->props[i];
            if (p->val.type != FACADE_VAL_STRING || !p->val.as.s) continue;
            FacadeNode *n = &t3->nodes[p->node_idx];
            if (n->opcode == WIDGET_TRANSLATE) continue;
            if (strcmp(p->val.as.s, "Hello") == 0) hello = 1;
        }
        ASSERT(hello, "en→de falls back to source en block");
        facade_tree_free(t3);
    }

    facade_tree_free(t);
    free(src);
}

int main(void) {
    log_init(NULL);
    init_fixture_dir();
    test_translate_parse();
    test_translate_replace();
    test_translate_language_blocks();

    log_info("translate tests: %d/%d passed", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
