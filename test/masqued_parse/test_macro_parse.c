/* test_macro_parse.c */
/* Tests for inline macro parsing and expansion (multi-pass) */

#define _POSIX_C_SOURCE 200809L
#include "../test_helpers.h"
#include "../../masque/src/masqued/parse/parser.h"
#include "../../masque/src/masqued/parse/opcodes.h"
#include "../../masque/src/log.h"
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

/* Helper: find a property by opcode on a specific node */
static const MasqueProperty *find_prop(const MasqueTree *t, uint32_t node_idx, int32_t opcode) {
	for (uint32_t i = 0; i < t->prop_count; i++) {
		if (t->props[i].node_idx == node_idx && t->props[i].opcode == opcode)
			return &t->props[i];
	}
	return NULL;
}

/* Helper: parse + expand macros */
static MasqueTree *parse_and_expand(const char *src, const char **err) {
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, err, &line, &col);
	if (!t) return NULL;

	MasqueTree *expanded = masque_expand_macros(t, err, &line, &col);
	if (!expanded) {
		masque_tree_free(t);
		return NULL;
	}
	return expanded;
}

/* Test: simple inline macro with one param */
static void test_inline_macro_simple(void) {
	log_debug("test_inline_macro_simple...");

	const char *src =
		"Window[\n"
		"  Macro[\n"
		"    name(Greeting)\n"
		"    params(msg)\n"
		"    Layout[\n"
		"      Label[ text($msg) ]\n"
		"    ]\n"
		"  ]\n"
		"  Greeting[ $msg(\"Hello\") ]\n"
		"]";

	const char *err;
	MasqueTree *t = parse_and_expand(src, &err);
	ASSERT(t != NULL, "parse+expand inline macro");
	if (!t) { log_error("  err: %s", err); return; }

	/* Find the expanded Label with text "Hello" */
	int found_label = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_LABEL) {
			const MasqueProperty *text = find_prop(t, i, PROP_TEXT);
			if (text && text->val.type == MASQUE_VAL_STRING &&
			    strcmp(text->val.as.s, "Hello") == 0) {
				found_label = 1;
				break;
			}
		}
	}
	ASSERT(found_label, "expanded Greeting has Label with text=Hello");

	masque_tree_free(t);
}

/* Test: macro with multiple params */
static void test_inline_macro_multi_param(void) {
	log_debug("test_inline_macro_multi_param...");

	const char *src =
		"Window[\n"
		"  Macro[\n"
		"    name(FontRow)\n"
		"    params(desc bind_name signal)\n"
		"    Layout[\n"
		"      Box[ orientation(\"horizontal\")\n"
		"        Label[ text($desc) ]\n"
		"        Label[ text(\"--\") Var[ bind($bind_name) ] ]\n"
		"        Button[ text(\"Select\") onclick($signal) ]\n"
		"      ]\n"
		"    ]\n"
		"  ]\n"
		"  FontRow[ $desc(\"Sans-serif\") $bind_name(\"sel_sans\") $signal(\"pick_sans\") ]\n"
		"]";

	const char *err;
	MasqueTree *t = parse_and_expand(src, &err);
	ASSERT(t != NULL, "parse+expand multi-param macro");
	if (!t) { log_error("  err: %s", err); return; }

	/* Find expanded Box with 3 children */
	int found_box = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_BOX) {
			found_box = 1;
			ASSERT(t->nodes[i].child_count == 3, "Box has 3 children");
			break;
		}
	}
	ASSERT(found_box, "expanded FontRow has Box");

	/* Find Label with text "Sans-serif" */
	int found_label = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_LABEL) {
			const MasqueProperty *text = find_prop(t, i, PROP_TEXT);
			if (text && text->val.type == MASQUE_VAL_STRING &&
			    strcmp(text->val.as.s, "Sans-serif") == 0) {
				found_label = 1;
				break;
			}
		}
	}
	ASSERT(found_label, "Label has text=Sans-serif");

	masque_tree_free(t);
}

/* Test: macro used multiple times */
static void test_inline_macro_reuse(void) {
	log_debug("test_inline_macro_reuse...");

	const char *src =
		"Window[\n"
		"  Macro[\n"
		"    name(Item)\n"
		"    params(label)\n"
		"    Layout[\n"
		"      Label[ text($label) ]\n"
		"    ]\n"
		"  ]\n"
		"  Item[ $label(\"First\") ]\n"
		"  Item[ $label(\"Second\") ]\n"
		"  Item[ $label(\"Third\") ]\n"
		"]";

	const char *err;
	MasqueTree *t = parse_and_expand(src, &err);
	ASSERT(t != NULL, "parse+expand macro reuse");
	if (!t) { log_error("  err: %s", err); return; }

	/* Count expanded Labels */
	int label_count = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_LABEL) label_count++;
	}
	ASSERT(label_count == 3, "3 expanded Labels");

	masque_tree_free(t);
}

/* Test: macro with $param concatenated */
static void test_inline_macro_concat(void) {
	log_debug("test_inline_macro_concat...");

	const char *src =
		"Window[\n"
		"  Macro[\n"
		"    name(Channel)\n"
		"    params(num)\n"
		"    Layout[\n"
		"      Box[\n"
		"        Label[ text(\"Track \" ~ $num) ]\n"
		"        Button[ onclick(\"mute_\" ~ $num) text(\"Mute\") ]\n"
		"      ]\n"
		"    ]\n"
		"  ]\n"
		"  Channel[ $num(\"1\") ]\n"
		"  Channel[ $num(\"2\") ]\n"
		"]";

	const char *err;
	MasqueTree *t = parse_and_expand(src, &err);
	ASSERT(t != NULL, "parse+expand macro with concat");
	if (!t) { log_error("  err: %s", err); return; }

	/* Find Label with text "Track 1" */
	int found_track1 = 0;
	int found_track2 = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_LABEL) {
			const MasqueProperty *text = find_prop(t, i, PROP_TEXT);
			if (text && text->val.type == MASQUE_VAL_STRING) {
				if (strcmp(text->val.as.s, "Track 1") == 0) found_track1 = 1;
				if (strcmp(text->val.as.s, "Track 2") == 0) found_track2 = 1;
			}
		}
	}
	ASSERT(found_track1, "found Track 1");
	ASSERT(found_track2, "found Track 2");

	/* Find Button with onclick "mute_1" */
	int found_mute1 = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_BUTTON) {
			const MasqueProperty *onclick = find_prop(t, i, PROP_ONCLICK);
			if (onclick && onclick->val.type == MASQUE_VAL_STRING &&
			    strcmp(onclick->val.as.s, "mute_1") == 0) {
				found_mute1 = 1;
				break;
			}
		}
	}
	ASSERT(found_mute1, "found onclick=mute_1");

	masque_tree_free(t);
}

/* Test: no macros — normal parsing still works */
static void test_no_macros(void) {
	log_debug("test_no_macros...");

	const char *src = "Window[ title(\"Test\") Label[ text(\"Hello\") ] ]";
	const char *err;
	MasqueTree *t = parse_and_expand(src, &err);
	ASSERT(t != NULL, "parse without macros");
	if (!t) return;

	ASSERT(t->node_count == 3, "3 nodes (App + Window + Label)");
	masque_tree_free(t);
}

/* Test: unknown widget without macro → error from expansion pass */
static void test_unknown_widget_error(void) {
	log_debug("test_unknown_widget_error...");

	const char *src = "Window[ NoSuchWidget[ text(\"x\") ] ]";
	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse succeeds (unknown widgets allowed)");
	if (!t) return;

	/* Expand should fail on unknown widget */
	MasqueTree *expanded = masque_expand_macros(t, &err, &line, &col);
	ASSERT(expanded == NULL, "expand fails on unknown widget");
	ASSERT(err != NULL, "error message set");

	masque_tree_free(t);
}

/* Test: macro with @key translation references */
static void test_inline_macro_translation_keys(void) {
	log_debug("test_inline_macro_translation_keys...");

	const char *src =
		"Window[\n"
		"  Macro[\n"
		"    name(Tip)\n"
		"    params(icon)\n"
		"    Layout[\n"
		"      Label[ text(@greeting) ]\n"
		"    ]\n"
		"  ]\n"
		"  Tip[ $icon(\"star\") ]\n"
		"]";

	const char *err;
	MasqueTree *t = parse_and_expand(src, &err);
	ASSERT(t != NULL, "parse+expand macro with @key");
	if (!t) { log_error("  err: %s", err); return; }

	/* Find Label with text "@greeting" */
	int found = 0;
	for (uint32_t i = 0; i < t->node_count; i++) {
		if (t->nodes[i].opcode == WIDGET_LABEL) {
			const MasqueProperty *text = find_prop(t, i, PROP_TEXT);
			if (text && text->val.type == MASQUE_VAL_STRING &&
			    strcmp(text->val.as.s, "@greeting") == 0) {
				found = 1;
				break;
			}
		}
	}
	ASSERT(found, "Label has @greeting translation key");

	masque_tree_free(t);
}

int main(void) {
	log_init(NULL);
	init_fixture_dir();
	log_info("=== test_macro_parse ===");

	test_inline_macro_simple();
	test_inline_macro_multi_param();
	test_inline_macro_reuse();
	test_inline_macro_concat();
	test_no_macros();
	test_unknown_widget_error();
	test_inline_macro_translation_keys();

	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
