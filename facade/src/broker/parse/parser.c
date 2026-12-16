/* parser.c */
/* Recursive descent parser for .face syntax */
/* Multi-pass architecture: Parse → Expand → Validate → Translate → Emit */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "opcodes.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#include "scanner.c"

extern int32_t facade_lookup_widget(const char *str, size_t len);
extern int32_t facade_lookup_property(const char *str, size_t len);

/* --- Parser context --- */

typedef struct {
	FacadeTree  tree;
	Scanner     scanner;
	const char *err_msg;
	/* Owned copy for dynamic messages (C3: no function-static errmsg) */
	char        err_buf[256];
	int         err_line;
	int         err_col;
	int         has_error;
} Parser;

/* --- Forward declarations --- */

static uint32_t parse_widget(Parser *p);
static int      parse_property(Parser *p, uint32_t node_idx);
static int      parse_value(Parser *p, FacadeValue *out);
static void     parser_error(Parser *p, const char *msg);
static void     facade_tree_clear(FacadeTree *tree);
static uint32_t tree_add_node(Parser *p);
static uint32_t tree_add_prop(Parser *p);
static uint32_t tree_add_child_idx(Parser *p);
static int32_t  resolve_widget(const char *name, int len);
static int32_t  resolve_property(const char *name, int len);

/* --- Included parse modules --- */

#include "value_parse.c"
#include "property_parse.c"
#include "widget_parse.c"

/* --- Error --- */

/* Last facade_parse / facade_expand_macros failure text.
 * Ownership rule (C3): valid until the next call in this process.
 * Broker seat is single-threaded; not seat state. */
static char g_parse_err_out[256];

static const char *parse_err_publish(const char *msg) {
	if (!msg) {
		g_parse_err_out[0] = '\0';
		return NULL;
	}
	snprintf(g_parse_err_out, sizeof(g_parse_err_out), "%s", msg);
	return g_parse_err_out;
}

static void parser_error(Parser *p, const char *msg) {
	if (p->has_error) return;
	p->has_error = 1;
	/* Copy so callers may pass stack buffers; literals stay valid either way. */
	snprintf(p->err_buf, sizeof(p->err_buf), "%s", msg ? msg : "parse error");
	p->err_msg = p->err_buf;
	p->err_line = p->scanner.line;
	p->err_col = p->scanner.col;
	log_debug("parse error: %s at %d:%d", p->err_msg, p->scanner.line, p->scanner.col);
}

/* --- Tree growth --- */

static uint32_t tree_add_node(Parser *p) {
	FacadeTree *t = &p->tree;
	if (t->node_count >= t->node_cap) {
		uint32_t cap = t->node_cap ? t->node_cap * 2 : 16;
		FacadeNode *tmp = realloc(t->nodes, cap * sizeof(FacadeNode));
		if (!tmp) { parser_error(p, "out of memory"); return UINT32_MAX; }
		t->nodes = tmp;
		t->node_cap = cap;
	}
	uint32_t idx = t->node_count++;
	memset(&t->nodes[idx], 0, sizeof(FacadeNode));
	t->nodes[idx].node_id = FACADE_NODE_UNASSIGNED;
	return idx;
}

static uint32_t tree_add_prop(Parser *p) {
	FacadeTree *t = &p->tree;
	if (t->prop_count >= t->prop_cap) {
		uint32_t cap = t->prop_cap ? t->prop_cap * 2 : 16;
		FacadeProperty *tmp = realloc(t->props, cap * sizeof(FacadeProperty));
		if (!tmp) { parser_error(p, "out of memory"); return UINT32_MAX; }
		t->props = tmp;
		t->prop_cap = cap;
	}
	return t->prop_count++;
}

static uint32_t tree_add_child_idx(Parser *p) {
	FacadeTree *t = &p->tree;
	if (t->child_count >= t->child_cap) {
		uint32_t cap = t->child_cap ? t->child_cap * 2 : 16;
		uint32_t *tmp = realloc(t->children, cap * sizeof(uint32_t));
		if (!tmp) { parser_error(p, "out of memory"); return UINT32_MAX; }
		t->children = tmp;
		t->child_cap = cap;
	}
	return t->child_count++;
}

/* --- Name resolution (generated lookups) --- */

static int32_t resolve_widget(const char *name, int len) {
	return facade_lookup_widget(name, (size_t)len);
}

static int32_t resolve_property(const char *name, int len) {
	return facade_lookup_property(name, (size_t)len);
}

/* --- Public API --- */

static void facade_tree_clear(FacadeTree *tree) {
	if (!tree) return;
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].val.type == FACADE_VAL_STRING && tree->props[i].val.as.s)
			free(tree->props[i].val.as.s);
	}
	free(tree->nodes);
	free(tree->props);
	free(tree->children);
	tree->nodes = NULL;
	tree->props = NULL;
	tree->children = NULL;
	tree->node_count = tree->prop_count = tree->child_count = 0;
}

FacadeTree *facade_parse(const char *source, const char *app_name,
                         const char **err_msg, int *err_line, int *err_col) {
	Parser p;
	memset(&p, 0, sizeof(Parser));
	p.scanner = scanner_init(source);

	scanner_skip_ws(&p.scanner);
	uint32_t root_idx = parse_widget(&p);
	if (root_idx == UINT32_MAX) {
		if (err_msg) *err_msg = parse_err_publish(p.err_msg);
		if (err_line) *err_line = p.err_line;
		if (err_col) *err_col = p.err_col;
		facade_tree_clear(&p.tree);
		return NULL;
	}

	/* Collect any sibling top-level widgets */
	uint32_t siblings[64];
	uint32_t num_siblings = 0;
	siblings[num_siblings++] = root_idx;

	while (!p.has_error) {
		scanner_skip_ws(&p.scanner);
		char c = scanner_peek(&p.scanner);
		if (c == '\0') break;
		if (!isupper((unsigned char)c)) break;
		uint32_t sib_idx = parse_widget(&p);
		if (sib_idx == UINT32_MAX) break;
		if (num_siblings < 64)
			siblings[num_siblings++] = sib_idx;
	}

	/* Ensure root is always App */
	if (p.tree.nodes[root_idx].opcode != WIDGET_APP) {
		/* Create synthetic App node */
		uint32_t app_idx = tree_add_node(&p);
		if (app_idx == UINT32_MAX) {
			facade_tree_clear(&p.tree);
			return NULL;
		}
		FacadeNode *app = &p.tree.nodes[app_idx];
		app->opcode = WIDGET_APP;
		app->line = p.tree.nodes[root_idx].line;
		app->col = p.tree.nodes[root_idx].col;

		/* Add name property if provided */
		if (app_name && app_name[0]) {
			uint32_t pidx = tree_add_prop(&p);
			if (pidx != UINT32_MAX) {
				FacadeProperty *prop = &p.tree.props[pidx];
				prop->opcode = PROP_NAME;
				prop->val.type = FACADE_VAL_STRING;
				prop->val.as.s = strdup(app_name);
				prop->line = app->line;
				prop->col = app->col;
				prop->node_idx = app_idx;
				app->prop_start = pidx;
				app->prop_count = 1;
			}
		}

		/* Reparent all siblings as children of App */
		app->child_count = num_siblings;
		if (num_siblings > 0) {
			uint32_t ci = tree_add_child_idx(&p);
			if (ci == UINT32_MAX) {
				facade_tree_clear(&p.tree);
				return NULL;
			}
			app->child_start = ci;
			for (uint32_t i = 0; i < num_siblings; i++)
				p.tree.children[ci + i] = siblings[i];
		}

		root_idx = app_idx;
		p.tree.root_idx = app_idx;
	} else {
		/* Root is already App — add siblings as children */
		FacadeNode *root = &p.tree.nodes[root_idx];
		if (num_siblings > 1) {
			uint32_t ci = tree_add_child_idx(&p);
			if (ci != UINT32_MAX) {
				root->child_start = ci;
				root->child_count = num_siblings;
				for (uint32_t i = 0; i < num_siblings; i++)
					p.tree.children[ci + i] = siblings[i];
			}
		}
	}

	/* Compact children array */
	{
		uint32_t *new_children = malloc(p.tree.child_count * sizeof(uint32_t));
		if (new_children) {
			uint32_t wpos = 0;
			for (uint32_t i = 0; i < p.tree.node_count; i++) {
				FacadeNode *n = &p.tree.nodes[i];
				if (n->child_count == 0) continue;
				uint32_t old_start = n->child_start;
				n->child_start = wpos;
				for (uint32_t j = 0; j < n->child_count; j++)
					new_children[wpos + j] = p.tree.children[old_start + j];
				wpos += n->child_count;
			}
			free(p.tree.children);
			p.tree.children = new_children;
			p.tree.child_count = wpos;
			p.tree.child_cap = wpos;
		}
	}

	if (p.has_error) {
		if (err_msg) *err_msg = parse_err_publish(p.err_msg);
		if (err_line) *err_line = p.err_line;
		if (err_col) *err_col = p.err_col;
		facade_tree_clear(&p.tree);
		return NULL;
	}

	FacadeTree *result = malloc(sizeof(FacadeTree));
	if (!result) {
		facade_tree_clear(&p.tree);
		if (err_msg) *err_msg = parse_err_publish("out of memory");
		return NULL;
	}
	*result = p.tree;
	return result;
}

void facade_tree_free(FacadeTree *tree) {
	if (!tree) return;
	facade_tree_clear(tree);
	free(tree);
}
