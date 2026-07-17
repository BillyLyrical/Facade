/* test_parse_binding.c */
/* Binding and Var widget tests */

#include "../test_helpers.h"
#include "../../masque/src/masqued/parse/parser.h"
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

static MasqueNode *first_child_of_root(const MasqueTree *t) {
	MasqueNode *app = &t->nodes[t->root_idx];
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

/* Var[ bind("counter") ] as child widget of Label */
static void test_var_as_child(void) {
	log_debug("test_var_as_child...");
	char *src = read_file(fpath("binding.masque"));
	ASSERT(src != NULL, "read binding.masque");

	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse binding.masque");
	if (!t) { free(src); return; }

	/* Validate — should pass */
	MasqueErrorList errs = masque_validate(t);
	ASSERT(errs.count == 0, "validation passes");
	masque_error_free(errs);

	MasqueNode *win = first_child_of_root(t);
	MasqueNode *box = &t->nodes[t->children[win->child_start]];
	MasqueNode *label = &t->nodes[t->children[box->child_start]];

	ASSERT(label->opcode == 6, "Label opcode = 6");
	ASSERT(label->prop_count == 1, "Label has 1 prop (text)");
	ASSERT(label->child_count == 1, "Label has 1 child (Var widget)");

	MasqueNode *var = &t->nodes[t->children[label->child_start]];
	ASSERT(var->opcode == 4, "Var opcode = 4");
	ASSERT(var->prop_count == 1, "Var has 1 prop (bind)");

	MasqueProperty *p = &t->props[var->prop_start];
	ASSERT(p->opcode == 9, "PROP_BIND");
	ASSERT(p->val.type == MASQUE_VAL_BINDING, "bind is binding");
	ASSERT(strcmp(p->val.as.binding.var_name, "counter") == 0, "bind = 'counter'");

	masque_tree_free(t);
	free(src);
}

/* bind("foo") on a non-Var widget should fail validation */
static void test_bind_rejected_on_label(void) {
	log_debug("test_bind_rejected_on_label...");
	const char *src = "Window[ Label[ text(\"0\") bind(\"counter\") ] ]";
	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse succeeds (validation is separate)");
	if (!t) return;

	MasqueErrorList errs = masque_validate(t);
	ASSERT(errs.count > 0, "validation rejects bind on Label");
	masque_error_free(errs);
	masque_tree_free(t);
}

/* bind("foo") on a non-Var widget should fail validation for Button too */
static void test_bind_rejected_on_button(void) {
	log_debug("test_bind_rejected_on_button...");
	const char *src = "Window[ Button[ text(\"X\") bind(\"x\") ] ]";
	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse succeeds");
	if (!t) return;

	MasqueErrorList errs = masque_validate(t);
	ASSERT(errs.count > 0, "validation rejects bind on Button");
	masque_error_free(errs);
	masque_tree_free(t);
}

/* Var[ bind("counter") default("0") ] with default */
static void test_var_with_default(void) {
	log_debug("test_var_with_default...");
	char *src = read_file(fpath("var_default.masque"));
	ASSERT(src != NULL, "read var_default.masque");

	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse var_default.masque");
	if (!t) { free(src); return; }

	MasqueErrorList errs = masque_validate(t);
	ASSERT(errs.count == 0, "validation passes");
	masque_error_free(errs);

	MasqueNode *win = first_child_of_root(t);
	MasqueNode *box = &t->nodes[t->children[win->child_start]];
	MasqueNode *label = &t->nodes[t->children[box->child_start]];

	ASSERT(label->prop_count == 1, "Label has 1 prop (text)");
	ASSERT(label->child_count == 1, "Label has 1 child (Var)");

	MasqueNode *var = &t->nodes[t->children[label->child_start]];
	ASSERT(var->opcode == 4, "Var opcode = 4");
	ASSERT(var->prop_count == 2, "Var has 2 props (bind + default)");

	MasqueProperty *p0 = &t->props[var->prop_start];
	ASSERT(p0->opcode == 9, "PROP_BIND");
	ASSERT(p0->val.type == MASQUE_VAL_BINDING, "bind is binding");
	ASSERT(strcmp(p0->val.as.binding.var_name, "counter") == 0, "bind = 'counter'");

	MasqueProperty *p1 = &t->props[var->prop_start + 1];
	ASSERT(p1->opcode == 10, "PROP_DEFAULT");
	ASSERT(p1->val.type == MASQUE_VAL_STRING, "default is string");
	ASSERT(strcmp(p1->val.as.s, "0") == 0, "default = '0'");

	masque_tree_free(t);
	free(src);
}

/* Var with int default */
static void test_var_int_default(void) {
	log_debug("test_var_int_default...");
	const char *src = "Window[ Slider[ value(50) Var[ bind(\"vol\") default(50) ] ] ]";
	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse slider with int default");
	if (!t) return;

	MasqueErrorList errs = masque_validate(t);
	ASSERT(errs.count == 0, "validation passes");
	masque_error_free(errs);

	MasqueNode *win = first_child_of_root(t);
	MasqueNode *slider = &t->nodes[t->children[win->child_start]];
	ASSERT(slider->prop_count == 1, "Slider has 1 prop");
	ASSERT(slider->child_count == 1, "Slider has 1 child (Var)");

	MasqueNode *var = &t->nodes[t->children[slider->child_start]];
	ASSERT(var->prop_count == 2, "Var has 2 props (bind + default)");

	MasqueProperty *p0 = &t->props[var->prop_start];
	ASSERT(p0->opcode == 9, "PROP_BIND");
	ASSERT(p0->val.type == MASQUE_VAL_BINDING, "bind is binding");
	ASSERT(strcmp(p0->val.as.binding.var_name, "vol") == 0, "bind = 'vol'");

	MasqueProperty *p1 = &t->props[var->prop_start + 1];
	ASSERT(p1->opcode == 10, "PROP_DEFAULT");
	ASSERT(p1->val.type == MASQUE_VAL_INT, "default is int");
	ASSERT(p1->val.as.i == 50, "default = 50");

	masque_tree_free(t);
}

/* Var + signal on same widget */
static void test_var_with_signal(void) {
	log_debug("test_var_with_signal...");
	const char *src = "Window[ Entry[ placeholder(\"Search...\") Var[ bind(\"query\") ] onchange(\"on_search\") ] ]";
	const char *err;
	int line, col;
	MasqueTree *t = masque_parse(src, NULL, &err, &line, &col);
	ASSERT(t != NULL, "parse entry with Var + onchange");
	if (!t) return;

	MasqueErrorList errs = masque_validate(t);
	ASSERT(errs.count == 0, "validation passes");
	masque_error_free(errs);

	MasqueNode *win = first_child_of_root(t);
	MasqueNode *entry = &t->nodes[t->children[win->child_start]];
	ASSERT(entry->opcode == 14, "Entry opcode = 14");
	ASSERT(entry->prop_count == 2, "Entry has 2 props (placeholder + onchange)");
	ASSERT(entry->child_count == 1, "Entry has 1 child (Var)");

	masque_tree_free(t);
}

int main(void) {
	log_init(NULL);
	init_fixture_dir();
	log_info("=== test_parse_binding ===");
	test_var_as_child();
	test_bind_rejected_on_label();
	test_bind_rejected_on_button();
	test_var_with_default();
	test_var_int_default();
	test_var_with_signal();
	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
