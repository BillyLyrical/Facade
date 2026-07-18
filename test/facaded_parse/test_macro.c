/* test_macro.c */
/* Tests for macro_serialize, macro_registry, macro_expand */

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

/* --- Helpers to build ASTs programmatically --- */

static FacadeTree *make_tree(void) {
	FacadeTree *t = calloc(1, sizeof(FacadeTree));
	return t;
}

static uint32_t add_node(FacadeTree *t, int32_t opcode) {
	uint32_t idx = t->node_count++;
	t->nodes = realloc(t->nodes, t->node_count * sizeof(FacadeNode));
	memset(&t->nodes[idx], 0, sizeof(FacadeNode));
	t->nodes[idx].opcode = opcode;
	t->nodes[idx].node_id = FACADE_NODE_UNASSIGNED;
	return idx;
}

static uint32_t add_prop(FacadeTree *t, uint32_t node_idx,
                         int32_t opcode, FacadeValue val) {
	uint32_t pidx = t->prop_count++;
	t->props = realloc(t->props, t->prop_count * sizeof(FacadeProperty));
	t->props[pidx].opcode = opcode;
	t->props[pidx].val = val;
	t->props[pidx].line = 1;
	t->props[pidx].col = 1;
	t->props[pidx].node_idx = node_idx;

	FacadeNode *n = &t->nodes[node_idx];
	if (n->prop_count == 0) n->prop_start = pidx;
	n->prop_count++;
	return pidx;
}

static uint32_t add_child(FacadeTree *t, uint32_t parent_idx, uint32_t child_idx) {
	uint32_t cidx = t->child_count++;
	t->children = realloc(t->children, t->child_count * sizeof(uint32_t));
	t->children[cidx] = child_idx;

	FacadeNode *n = &t->nodes[parent_idx];
	if (n->child_count == 0) n->child_start = cidx;
	n->child_count++;
	return cidx;
}

static FacadeValue val_str(const char *s) {
	FacadeValue v = {0};
	v.type = FACADE_VAL_STRING;
	v.as.s = s ? strdup(s) : NULL;
	return v;
}

/* --- Serialize round-trip test --- */

static void test_serialize_roundtrip(void) {
	log_debug("test_serialize_roundtrip...");

	/* Build a simple tree: Box[ orientation("vertical") Label[ text("Hello") ] ] */
	FacadeTree *t = make_tree();
	uint32_t box = add_node(t, WIDGET_BOX);
	uint32_t label = add_node(t, WIDGET_LABEL);

	add_prop(t, box, PROP_ORIENTATION, val_str("vertical"));
	add_prop(t, label, PROP_TEXT, val_str("Hello"));
	add_child(t, box, label);
	t->root_idx = box;

	/* Serialize */
	uint32_t sz = 0;
	uint8_t *data = macro_serialize(t, &sz);
	ASSERT(data != NULL, "serialize returned data");
	ASSERT(sz > 0, "serialize returned size > 0");

	/* Deserialize */
	FacadeTree *t2 = macro_deserialize(data, sz);
	ASSERT(t2 != NULL, "deserialize returned tree");
	ASSERT(t2->node_count == t->node_count, "node count matches");
	ASSERT(t2->prop_count == t->prop_count, "prop count matches");
	ASSERT(t2->child_count == t->child_count, "child count matches");

	/* Check node opcodes */
	ASSERT(t2->nodes[0].opcode == WIDGET_BOX, "node 0 is Box");
	ASSERT(t2->nodes[1].opcode == WIDGET_LABEL, "node 1 is Label");

	/* Check properties */
	ASSERT(t2->props[0].opcode == PROP_ORIENTATION, "prop 0 is orientation");
	ASSERT(t2->props[0].val.type == FACADE_VAL_STRING, "orientation is string");
	ASSERT(strcmp(t2->props[0].val.as.s, "vertical") == 0, "orientation = vertical");

	ASSERT(t2->props[1].opcode == PROP_TEXT, "prop 1 is text");
	ASSERT(t2->props[1].val.type == FACADE_VAL_STRING, "text is string");
	ASSERT(strcmp(t2->props[1].val.as.s, "Hello") == 0, "text = Hello");

	/* Check children */
	ASSERT(t2->nodes[0].child_count == 1, "Box has 1 child");
	ASSERT(t2->children[t2->nodes[0].child_start] == 1, "child is node 1");

	/* Verify string independence (not shared pointer) */
	ASSERT(t2->props[0].val.as.s != t->props[0].val.as.s, "strings are independent");

	facade_tree_free(t2);
	free(data);
	facade_tree_free(t);
}

/* --- Serialize with binding value --- */

static void test_serialize_binding(void) {
	log_debug("test_serialize_binding...");

	FacadeTree *t = make_tree();
	uint32_t var = add_node(t, WIDGET_VAR);

	FacadeValue bind_val = {0};
	bind_val.type = FACADE_VAL_BINDING;
	strncpy(bind_val.as.binding.var_name, "counter", 63);
	bind_val.as.binding.has_default = 1;
	bind_val.as.binding.default_type = FACADE_VAL_STRING;
	bind_val.as.binding.default_val.s = strdup("0");
	add_prop(t, var, PROP_BIND, bind_val);

	uint32_t sz = 0;
	uint8_t *data = macro_serialize(t, &sz);
	ASSERT(data != NULL, "serialize binding");

	FacadeTree *t2 = macro_deserialize(data, sz);
	ASSERT(t2 != NULL, "deserialize binding");
	ASSERT(t2->props[0].val.type == FACADE_VAL_BINDING, "val is binding");
	ASSERT(strcmp(t2->props[0].val.as.binding.var_name, "counter") == 0, "var_name = counter");
	ASSERT(t2->props[0].val.as.binding.has_default == 1, "has default");
	ASSERT(strcmp(t2->props[0].val.as.binding.default_val.s, "0") == 0, "default = 0");

	facade_tree_free(t2);
	free(data);
	facade_tree_free(t);
}

/* --- Registry add/lookup --- */

static void test_registry_basic(void) {
	log_debug("test_registry_basic...");

	MacroRegistry *reg = macro_registry_new();
	ASSERT(reg != NULL, "registry created");

	/* Build a macro AST: Box[ orientation("vertical") ] */
	FacadeTree *t = make_tree();
	uint32_t box = add_node(t, WIDGET_BOX);
	add_prop(t, box, PROP_ORIENTATION, val_str("vertical"));
	t->root_idx = box;

	/* Register */
	const char *params[] = {"dir"};
	int rc = macro_registry_add(reg, "VBox", params, 1, t);
	ASSERT(rc == 0, "add macro VBox");

	/* Lookup */
	const MacroDef *def = macro_registry_lookup(reg, "VBox");
	ASSERT(def != NULL, "lookup VBox found");
	ASSERT(strcmp(def->name, "VBox") == 0, "name is VBox");
	ASSERT(def->param_count == 1, "1 param");
	ASSERT(strcmp(def->param_names[0], "dir") == 0, "param 0 is dir");

	/* Lookup nonexistent */
	ASSERT(macro_registry_lookup(reg, "NoSuchMacro") == NULL, "lookup missing returns NULL");

	facade_tree_free(t);
	macro_registry_free(reg);
}

/* --- Registry multiple macros --- */

static void test_registry_multiple(void) {
	log_debug("test_registry_multiple...");

	MacroRegistry *reg = macro_registry_new();

	/* Macro A */
	FacadeTree *a = make_tree();
	uint32_t na = add_node(a, WIDGET_LABEL);
	add_prop(a, na, PROP_TEXT, val_str("A"));
	a->root_idx = na;
	macro_registry_add(reg, "MacroA", NULL, 0, a);

	/* Macro B */
	FacadeTree *b = make_tree();
	uint32_t nb = add_node(b, WIDGET_BUTTON);
	add_prop(b, nb, PROP_TEXT, val_str("B"));
	b->root_idx = nb;
	const char *bp[] = {"label"};
	macro_registry_add(reg, "MacroB", bp, 1, b);

	/* Macro C */
	FacadeTree *c = make_tree();
	uint32_t nc = add_node(c, WIDGET_ENTRY);
	c->root_idx = nc;
	const char *cp[] = {"ph", "var"};
	macro_registry_add(reg, "MacroC", cp, 2, c);

	ASSERT(macro_registry_lookup(reg, "MacroA") != NULL, "find MacroA");
	ASSERT(macro_registry_lookup(reg, "MacroB") != NULL, "find MacroB");
	ASSERT(macro_registry_lookup(reg, "MacroC") != NULL, "find MacroC");
	ASSERT(macro_registry_lookup(reg, "MacroD") == NULL, "no MacroD");

	const MacroDef *mb = macro_registry_lookup(reg, "MacroB");
	ASSERT(mb->param_count == 1, "MacroB has 1 param");

	const MacroDef *mc = macro_registry_lookup(reg, "MacroC");
	ASSERT(mc->param_count == 2, "MacroC has 2 params");

	facade_tree_free(a);
	facade_tree_free(b);
	facade_tree_free(c);
	macro_registry_free(reg);
}

/* --- Macro expand with param substitution --- */

static void test_expand_substitute(void) {
	log_debug("test_expand_substitute...");

	/* Build macro AST: Label[ text("Track $num") ]
	 * The $num will be substituted. */
	FacadeTree *t = make_tree();
	uint32_t label = add_node(t, WIDGET_LABEL);
	add_prop(t, label, PROP_TEXT, val_str("Track $num"));
	t->root_idx = label;

	/* Serialize it (simulating what registry does) */
	uint32_t sz = 0;
	uint8_t *data = macro_serialize(t, &sz);
	ASSERT(data != NULL, "serialize macro");

	/* Create a MacroDef manually */
	MacroDef def;
	memset(&def, 0, sizeof(def));
	strncpy(def.name, "Channel", sizeof(def.name) - 1);
	def.param_names[0] = "num";
	def.param_count = 1;
	def.ast_data = data;
	def.ast_size = sz;

	/* Expand with num="5" */
	const char *values[] = {"5"};
	FacadeTree *expanded = macro_expand(&def, values, 1);
	ASSERT(expanded != NULL, "expand returned tree");
	ASSERT(expanded->node_count == 1, "1 node in expanded");
	ASSERT(expanded->prop_count == 1, "1 prop in expanded");

	/* Check substitution */
	ASSERT(expanded->props[0].val.type == FACADE_VAL_STRING, "text is string");
	ASSERT(strcmp(expanded->props[0].val.as.s, "Track 5") == 0, "text = Track 5");

	facade_tree_free(expanded);
	facade_tree_free(t);
}

/* --- Macro expand with $param at start --- */

static void test_expand_param_prefix(void) {
	log_debug("test_expand_param_prefix...");

	FacadeTree *t = make_tree();
	uint32_t label = add_node(t, WIDGET_LABEL);
	add_prop(t, label, PROP_TEXT, val_str("$name"));
	t->root_idx = label;

	uint32_t sz = 0;
	uint8_t *data = macro_serialize(t, &sz);

	MacroDef def;
	memset(&def, 0, sizeof(def));
	def.param_names[0] = "name";
	def.param_count = 1;
	def.ast_data = data;
	def.ast_size = sz;

	const char *values[] = {"Hello"};
	FacadeTree *expanded = macro_expand(&def, values, 1);
	ASSERT(expanded != NULL, "expand prefix param");
	ASSERT(strcmp(expanded->props[0].val.as.s, "Hello") == 0, "$name -> Hello");

	facade_tree_free(expanded);
	facade_tree_free(t);
}

/* --- Macro expand with $param concatenated --- */

static void test_expand_concat(void) {
	log_debug("test_expand_concat...");

	FacadeTree *t = make_tree();
	uint32_t label = add_node(t, WIDGET_LABEL);
	add_prop(t, label, PROP_TEXT, val_str("vol_$num"));
	t->root_idx = label;

	uint32_t sz = 0;
	uint8_t *data = macro_serialize(t, &sz);

	MacroDef def;
	memset(&def, 0, sizeof(def));
	def.param_names[0] = "num";
	def.param_count = 1;
	def.ast_data = data;
	def.ast_size = sz;

	const char *values[] = {"3"};
	FacadeTree *expanded = macro_expand(&def, values, 1);
	ASSERT(expanded != NULL, "expand concat");
	ASSERT(strcmp(expanded->props[0].val.as.s, "vol_3") == 0, "vol_$num -> vol_3");

	facade_tree_free(expanded);
	facade_tree_free(t);
}

/* --- Macro expand multi-param --- */

static void test_expand_multi_param(void) {
	log_debug("test_expand_multi_param...");

	FacadeTree *t = make_tree();
	uint32_t box = add_node(t, WIDGET_BOX);
	add_prop(t, box, PROP_ORIENTATION, val_str("horizontal"));
	uint32_t label = add_node(t, WIDGET_LABEL);
	add_prop(t, label, PROP_TEXT, val_str("$prefix $suffix"));
	add_child(t, box, label);
	t->root_idx = box;

	uint32_t sz = 0;
	uint8_t *data = macro_serialize(t, &sz);

	MacroDef def;
	memset(&def, 0, sizeof(def));
	def.param_names[0] = "prefix";
	def.param_names[1] = "suffix";
	def.param_count = 2;
	def.ast_data = data;
	def.ast_size = sz;

	const char *values[] = {"Hello", "World"};
	FacadeTree *expanded = macro_expand(&def, values, 2);
	ASSERT(expanded != NULL, "expand multi-param");
	ASSERT(expanded->node_count == 2, "2 nodes");
	ASSERT(expanded->child_count == 1, "1 child");

	/* Find the label's text prop */
	FacadeNode *lbl = &expanded->nodes[1];
	ASSERT(lbl->opcode == WIDGET_LABEL, "node 1 is Label");
	ASSERT(expanded->props[lbl->prop_start].val.type == FACADE_VAL_STRING, "text is string");
	ASSERT(strcmp(expanded->props[lbl->prop_start].val.as.s, "Hello World") == 0, "Hello World");

	facade_tree_free(expanded);
	facade_tree_free(t);
}

/* --- Splice test --- */

static void test_splice(void) {
	log_debug("test_splice...");

	/* Main tree: Window[ Label[ text("placeholder") ] ]
	 * We'll replace the Label with a Box[ Button[ text("Click") ] ] */

	/* Build main tree */
	FacadeTree *main = make_tree();
	uint32_t win = add_node(main, WIDGET_WINDOW);
	uint32_t label = add_node(main, WIDGET_LABEL);
	add_prop(main, label, PROP_TEXT, val_str("placeholder"));
	add_child(main, win, label);
	main->root_idx = win;

	/* Build expanded macro: Box[ Button[ text("Click") ] ] */
	FacadeTree *expanded = make_tree();
	uint32_t box = add_node(expanded, WIDGET_BOX);
	uint32_t btn = add_node(expanded, WIDGET_BUTTON);
	add_prop(expanded, btn, PROP_TEXT, val_str("Click"));
	add_child(expanded, box, btn);
	expanded->root_idx = box;

	/* Splice: replace label (node 1) with expanded */
	int rc = macro_splice(main, 1, expanded);
	ASSERT(rc == 0, "splice succeeded");

	/* After splice:
	 * - Window (node 0) still has 1 child
	 * - Box (node 2, from expanded) is now node 1's replacement
	 * - Button (node 3, from expanded) is Box's child
	 */
	ASSERT(main->node_count == 4, "4 nodes after splice (Window, old label, Box, Button)");

	/* Window's child should now point to the expanded Box structure */
	FacadeNode *w = &main->nodes[0];
	ASSERT(w->child_count == 1, "Window still has 1 child");

	/* The call node (index 1) should now have Box's children */
	FacadeNode *replaced = &main->nodes[1];
	ASSERT(replaced->child_count == 1, "replaced node has 1 child (Button)");

	/* Button text should be "Click" */
	uint32_t btn_idx = main->children[replaced->child_start];
	FacadeNode *button = &main->nodes[btn_idx];
	ASSERT(button->opcode == WIDGET_BUTTON, "child is Button");

	/* Find Button's text property */
	int found_text = 0;
	for (uint32_t i = 0; i < main->prop_count; i++) {
		if (main->props[i].node_idx == btn_idx &&
		    main->props[i].opcode == PROP_TEXT) {
			ASSERT(strcmp(main->props[i].val.as.s, "Click") == 0, "Button text = Click");
			found_text = 1;
			break;
		}
	}
	ASSERT(found_text, "found Button text property");

	facade_tree_free(expanded);
	facade_tree_free(main);
}

/* --- Splice with param substitution --- */

static void test_splice_with_params(void) {
	log_debug("test_splice_with_params...");

	/* Main tree: Window[ MacroCall[] ]
	 * Macro definition: Box[ Label[ text("$msg") ] ]
	 * Expansion with msg="Hi" → Box[ Label[ text("Hi") ] ] */

	FacadeTree *main = make_tree();
	uint32_t win = add_node(main, WIDGET_WINDOW);
	uint32_t call = add_node(main, WIDGET_ERROR); /* placeholder for macro call */
	add_child(main, win, call);
	main->root_idx = win;

	/* Build expanded macro with param already substituted */
	FacadeTree *expanded = make_tree();
	uint32_t box = add_node(expanded, WIDGET_BOX);
	uint32_t label = add_node(expanded, WIDGET_LABEL);
	add_prop(expanded, label, PROP_TEXT, val_str("Hi"));
	add_child(expanded, box, label);
	expanded->root_idx = box;

	int rc = macro_splice(main, 1, expanded);
	ASSERT(rc == 0, "splice with params succeeded");

	/* Verify the tree structure */
	ASSERT(main->node_count == 4, "4 nodes after splice");

	/* The call node should now be a Box */
	FacadeNode *replaced = &main->nodes[1];
	ASSERT(replaced->opcode == WIDGET_BOX, "replaced node is now Box");

	/* Box should have 1 child (Label) */
	ASSERT(replaced->child_count == 1, "Box has 1 child");

	uint32_t lbl_idx = main->children[replaced->child_start];
	FacadeNode *lbl = &main->nodes[lbl_idx];
	ASSERT(lbl->opcode == WIDGET_LABEL, "child is Label");

	/* Label text should be "Hi" */
	for (uint32_t i = 0; i < main->prop_count; i++) {
		if (main->props[i].node_idx == lbl_idx &&
		    main->props[i].opcode == PROP_TEXT) {
			ASSERT(strcmp(main->props[i].val.as.s, "Hi") == 0, "Label text = Hi");
			break;
		}
	}

	facade_tree_free(expanded);
	facade_tree_free(main);
}

/* --- Empty tree serialize --- */

static void test_serialize_empty(void) {
	log_debug("test_serialize_empty...");

	FacadeTree t;
	memset(&t, 0, sizeof(t));

	uint32_t sz = 0;
	uint8_t *data = macro_serialize(&t, &sz);
	ASSERT(data != NULL, "serialize empty tree");
	ASSERT(sz == 12, "empty tree is 12 bytes (header only)");

	FacadeTree *t2 = macro_deserialize(data, sz);
	ASSERT(t2 != NULL, "deserialize empty tree");
	ASSERT(t2->node_count == 0, "0 nodes");
	ASSERT(t2->prop_count == 0, "0 props");
	ASSERT(t2->child_count == 0, "0 children");

	facade_tree_free(t2);
	free(data);
}

/* --- Deserialize garbage data --- */

static void test_deserialize_invalid(void) {
	log_debug("test_deserialize_invalid...");

	/* Too short */
	ASSERT(macro_deserialize(NULL, 0) == NULL, "NULL data");
	ASSERT(macro_deserialize((uint8_t *)"abc", 3) == NULL, "too short");

	/* Header says 1000 nodes but buffer is tiny */
	uint8_t fake[20] = {0};
	uint32_t big = 1000;
	memcpy(fake, &big, 4);
	ASSERT(macro_deserialize(fake, sizeof(fake)) == NULL, "node count exceeds buffer");
}

/* --- Registry with NULL AST --- */

static void test_registry_null_ast(void) {
	log_debug("test_registry_null_ast...");

	MacroRegistry *reg = macro_registry_new();
	int rc = macro_registry_add(reg, "Empty", NULL, 0, NULL);
	ASSERT(rc == 0, "add macro with NULL AST");

	const MacroDef *def = macro_registry_lookup(reg, "Empty");
	ASSERT(def != NULL, "lookup Empty found");
	ASSERT(def->ast_data == NULL, "ast_data is NULL");
	ASSERT(def->ast_size == 0, "ast_size is 0");

	macro_registry_free(reg);
}

int main(void) {
	log_info("=== test_macro ===");

	/* Serialize */
	test_serialize_roundtrip();
	test_serialize_binding();
	test_serialize_empty();
	test_deserialize_invalid();

	/* Registry */
	test_registry_basic();
	test_registry_multiple();
	test_registry_null_ast();

	/* Expand */
	test_expand_substitute();
	test_expand_param_prefix();
	test_expand_concat();
	test_expand_multi_param();

	/* Splice */
	test_splice();
	test_splice_with_params();

	log_info("%d/%d passed", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
