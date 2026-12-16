/* macro_expand_pass.c */
/* Macro expansion pass: walks AST, expands Macro definitions and calls. */
/* Separate compilation unit — operates on FacadeTree from parser.h. */
/* Runs after parse (Pass 1), before validate (Pass 3). */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "opcodes.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Helper: find a property by opcode on a node --- */

static const FacadeProperty *find_prop(const FacadeTree *t, uint32_t node_idx, int32_t opcode) {
	for (uint32_t i = 0; i < t->prop_count; i++) {
		if (t->props[i].node_idx == node_idx && t->props[i].opcode == opcode)
			return &t->props[i];
	}
	return NULL;
}

/* --- Step 1: Collect Macro definitions from the AST --- */
/* Walk the tree, find WIDGET_MACRO nodes, extract name/params/Layout, register. */

static int collect_macros(FacadeTree *tree, MacroRegistry *reg,
                          const char **err_msg, int *err_line, int *err_col) {
	for (uint32_t i = 0; i < tree->node_count; i++) {
		FacadeNode *node = &tree->nodes[i];
		if (node->opcode != WIDGET_MACRO) continue;

		/* Extract name */
		const FacadeProperty *name_prop = find_prop(tree, i, PROP_NAME);
		if (!name_prop || name_prop->val.type != FACADE_VAL_STRING || !name_prop->val.as.s) {
			if (err_msg) *err_msg = "Macro missing name() property";
			if (err_line) *err_line = node->line;
			if (err_col) *err_col = node->col;
			return -1;
		}
		const char *macro_name = name_prop->val.as.s;

		/* Extract params (space-separated names) */
		char *param_names[16];
		uint32_t param_count = 0;
		const FacadeProperty *params_prop = find_prop(tree, i, PROP_PARAMS);
		if (params_prop && params_prop->val.type == FACADE_VAL_STRING && params_prop->val.as.s) {
			char buf[256];
			strncpy(buf, params_prop->val.as.s, sizeof(buf) - 1);
			buf[sizeof(buf) - 1] = '\0';
			char *tok = strtok(buf, " ");
			while (tok && param_count < 16) {
				param_names[param_count++] = strdup(tok);
				tok = strtok(NULL, " ");
			}
		}

		/* Find Layout child (WIDGET_LAYOUT) */
		uint32_t layout_idx = UINT32_MAX;
		for (uint32_t j = 0; j < node->child_count; j++) {
			uint32_t child_idx = tree->children[node->child_start + j];
			if (tree->nodes[child_idx].opcode == WIDGET_LAYOUT) {
				layout_idx = child_idx;
				break;
			}
		}

		if (layout_idx == UINT32_MAX) {
			if (err_msg) *err_msg = "Macro missing Layout[] child";
			if (err_line) *err_line = node->line;
			if (err_col) *err_col = node->col;
			return -1;
		}

		/* The Layout's children are the macro body.
		 * Serialize the Layout's children directly (skip the Layout wrapper). */
		FacadeNode *layout_node = &tree->nodes[layout_idx];
		if (layout_node->child_count == 0) {
			if (err_msg) *err_msg = "Macro Layout is empty";
			if (err_line) *err_line = node->line;
			if (err_col) *err_col = node->col;
			return -1;
		}

		FacadeTree *layout_tree = calloc(1, sizeof(FacadeTree));
		if (!layout_tree) {
			if (err_msg) *err_msg = "out of memory";
			return -1;
		}

		/* Collect all nodes in the Layout subtree via BFS, starting from Layout's children */
		uint32_t queue[256];
		uint32_t qhead = 0, qtail = 0;
		uint32_t node_map[256]; /* old_idx -> new_idx */
		memset(node_map, 0xFF, sizeof(node_map));

		/* Root is the first child of Layout */
		uint32_t first_child = tree->children[layout_node->child_start];
		queue[qtail++] = first_child;
		node_map[first_child] = 0;

		/* Add root node */
		layout_tree->nodes = realloc(layout_tree->nodes, sizeof(FacadeNode));
		layout_tree->nodes[0] = tree->nodes[first_child];
		layout_tree->nodes[0].child_count = 0;
		layout_tree->nodes[0].prop_count = 0;
		layout_tree->node_count = 1;
		layout_tree->node_cap = 1;

		while (qhead < qtail && qhead < 256) {
			uint32_t old_idx = queue[qhead++];
			uint32_t new_idx = node_map[old_idx];
			FacadeNode *old_node = &tree->nodes[old_idx];

			/* Copy children */
			for (uint32_t c = 0; c < old_node->child_count; c++) {
				uint32_t old_child = tree->children[old_node->child_start + c];
				uint32_t new_child = layout_tree->node_count++;

				/* Grow nodes array */
				layout_tree->nodes = realloc(layout_tree->nodes,
				    layout_tree->node_count * sizeof(FacadeNode));
				layout_tree->nodes[new_child] = tree->nodes[old_child];
				layout_tree->nodes[new_child].child_count = 0;
				layout_tree->nodes[new_child].prop_count = 0;
				layout_tree->node_cap = layout_tree->node_count;

				node_map[old_child] = new_child;
				if (qtail < 256) queue[qtail++] = old_child;

				/* Add child reference to parent */
				uint32_t ci = layout_tree->child_count++;
				layout_tree->children = realloc(layout_tree->children,
				    layout_tree->child_count * sizeof(uint32_t));
				layout_tree->children[ci] = new_child;

				if (layout_tree->nodes[new_idx].child_count == 0)
					layout_tree->nodes[new_idx].child_start = ci;
				layout_tree->nodes[new_idx].child_count++;
			}

			/* Copy properties */
			for (uint32_t pi = 0; pi < tree->prop_count; pi++) {
				if (tree->props[pi].node_idx != old_idx) continue;
				/* Skip meta properties (name, params) */
				if (tree->props[pi].opcode == PROP_NAME ||
				    tree->props[pi].opcode == PROP_PARAMS) continue;

				uint32_t pidx = layout_tree->prop_count++;
				layout_tree->props = realloc(layout_tree->props,
				    layout_tree->prop_count * sizeof(FacadeProperty));
				layout_tree->props[pidx] = tree->props[pi];
				layout_tree->props[pidx].node_idx = new_idx;
				layout_tree->prop_cap = layout_tree->prop_count;

				/* Deep-clone string values */
				FacadeProperty *prop = &layout_tree->props[pidx];
				if (prop->val.type == FACADE_VAL_STRING && prop->val.as.s) {
					prop->val.as.s = strdup(prop->val.as.s);
				} else if (prop->val.type == FACADE_VAL_BINDING &&
				           prop->val.as.binding.has_default &&
				           prop->val.as.binding.default_type == FACADE_VAL_STRING &&
				           prop->val.as.binding.default_val.s) {
					prop->val.as.binding.default_val.s = strdup(prop->val.as.binding.default_val.s);
				}
			}
		}

		layout_tree->root_idx = 0;

		/* Register */
		if (macro_registry_add(reg, macro_name, (const char **)param_names,
		                       param_count, layout_tree) != 0) {
			for (uint32_t pi = 0; pi < param_count; pi++) free(param_names[pi]);
			if (err_msg) *err_msg = "failed to register macro";
			facade_tree_free(layout_tree);
			return -1;
		}
		for (uint32_t pi = 0; pi < param_count; pi++) free(param_names[pi]);
		facade_tree_free(layout_tree);

		log_debug("macro_expand: registered '%s' with %u params", macro_name, param_count);
	}

	return 0;
}

/* --- Step 2: Expand WIDGET_UNRESOLVED nodes that match registered macros --- */

static FacadeTree *expand_macros(FacadeTree *tree, MacroRegistry *reg,
                                  const char **err_msg, int *err_line, int *err_col) {
	/* First pass: collect macro definitions */
	if (collect_macros(tree, reg, err_msg, err_line, err_col) != 0)
		return NULL;

	/* Second pass: expand unresolved nodes */
	/* We iterate until no more expansions happen (handles nested macros). */
	int changed;
	int iterations = 0;
	do {
		changed = 0;
		for (uint32_t i = 0; i < tree->node_count; i++) {
			FacadeNode *node = &tree->nodes[i];
			if (node->opcode != WIDGET_UNRESOLVED) continue;

			/* Get the widget name */
			const FacadeProperty *name_prop = find_prop(tree, i, PROP_NAME);
			if (!name_prop || name_prop->val.type != FACADE_VAL_STRING || !name_prop->val.as.s)
				continue;

			const MacroDef *def = macro_registry_lookup(reg, name_prop->val.as.s);
			if (!def) {
				if (err_msg) {
					/* Ownership: valid until next expand/parse in this process
					 * (same rule as facade_parse err_msg — C3). */
					static char err_buf[128];
					snprintf(err_buf, sizeof(err_buf), "unknown widget '%s'", name_prop->val.as.s);
					*err_msg = err_buf;
				}
				if (err_line) *err_line = node->line;
				if (err_col) *err_col = node->col;
				return NULL;
			}

			/* Collect param values from the unresolved node's PROP_PARAMS properties */
			const char *param_values[16];
			uint32_t param_count = 0;
			for (uint32_t pi = 0; pi < tree->prop_count && param_count < 16; pi++) {
				if (tree->props[pi].node_idx != i) continue;
				if (tree->props[pi].opcode != PROP_PARAMS) continue;
				if (tree->props[pi].val.type == FACADE_VAL_STRING && tree->props[pi].val.as.s) {
					param_values[param_count++] = tree->props[pi].val.as.s;
				} else {
					param_values[param_count++] = "";
				}
			}

			/* Expand: clone macro body, substitute params */
			log_debug("macro_expand_pass: expanding '%s' with %u params", name_prop->val.as.s, param_count);

			FacadeTree *expanded = macro_expand(def, param_values, param_count);
			if (!expanded) {
				if (err_msg) *err_msg = "macro expansion failed";
				if (err_line) *err_line = node->line;
				if (err_col) *err_col = node->col;
				return NULL;
			}

			/* Splice expanded tree into main tree, replacing the unresolved node */
			if (macro_splice(tree, i, expanded) != 0) {
				if (err_msg) *err_msg = "macro splice failed";
				facade_tree_free(expanded);
				return NULL;
			}
			facade_tree_free(expanded);

			changed = 1;
			break; /* restart iteration since indices shifted */
		}
		iterations++;
	} while (changed && iterations < 32);

	/* Remove WIDGET_MACRO nodes and their subtrees (consumed by expansion).
	 * Mark as WIDGET_END so emitter skips them. The Layout and its children
	 * (the macro body template) are ghost nodes after registration — they
	 * must be cleaned up to avoid confusing tests and the emitter. */
	for (uint32_t i = 0; i < tree->node_count; i++) {
		if (tree->nodes[i].opcode != WIDGET_MACRO) continue;
		/* BFS to mark Macro + Layout + all body descendants as END */
		uint32_t queue[256];
		uint32_t qh = 0, qt = 0;
		queue[qt++] = i;
		while (qh < qt && qh < 256) {
			uint32_t idx = queue[qh++];
			tree->nodes[idx].opcode = WIDGET_END;
			FacadeNode *n = &tree->nodes[idx];
			for (uint32_t c = 0; c < n->child_count && qt < 256; c++)
				queue[qt++] = tree->children[n->child_start + c];
		}
	}

	return tree;
}

/* --- Public API --- */

FacadeTree *facade_expand_macros(FacadeTree *tree,
                                  const char **err_msg, int *err_line, int *err_col) {
	if (!tree) return NULL;

	MacroRegistry *reg = macro_registry_new();
	if (!reg) {
		if (err_msg) *err_msg = "out of memory";
		return NULL;
	}

	FacadeTree *result = expand_macros(tree, reg, err_msg, err_line, err_col);
	macro_registry_free(reg);

	return result;
}
