/* macro_expand.c */
/* Macro expansion: clone AST fragment, substitute params, splice into tree. */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "opcodes.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Max nesting depth for macro expansion (cycle detection) */
#define MACRO_MAX_DEPTH 32

/* --- Param substitution in strings --- */

/* Replace all occurrences of "$name" in `src` with `value`.
 * Returns a new heap-allocated string. Caller must free. */
static char *substitute_param(const char *src, const char *name, const char *value) {
	if (!src || !name || !value) return src ? strdup(src) : NULL;

	/* Count occurrences */
	const char *p = src;
	uint32_t count = 0;
	size_t name_len = strlen(name);
	while ((p = strstr(p, name)) != NULL) {
		count++;
		p += name_len;
	}

	if (count == 0) return strdup(src);

	size_t src_len = strlen(src);
	size_t val_len = strlen(value);
	/* Worst case: every occurrence is replaced */
	size_t buf_len = src_len + count * (val_len > name_len ? val_len - name_len : 0) + 1;
	char *buf = malloc(buf_len);
	if (!buf) return strdup(src);

	const char *r = src;
	char *w = buf;
	while (*r) {
		const char *match = strstr(r, name);
		if (match) {
			/* Copy text before match */
			size_t prefix = (size_t)(match - r);
			memcpy(w, r, prefix);
			w += prefix;
			/* Copy replacement */
			memcpy(w, value, val_len);
			w += val_len;
			r = match + name_len;
		} else {
			/* Copy rest */
			size_t rest = strlen(r);
			memcpy(w, r, rest + 1);
			w += rest;
			r += rest;
		}
	}
	*w = '\0';
	return buf;
}

/* Substitute all params in a string value.
 * `$param` references are replaced with the corresponding param value.
 * Returns a new heap-allocated string, or NULL if no substitution needed. */
static char *substitute_all_params(const char *src,
                                   const char **param_names,
                                   const char **param_values,
                                   uint32_t param_count) {
	if (!src || !param_names || !param_values) return NULL;

	char *result = strdup(src);
	if (!result) return NULL;

	for (uint32_t i = 0; i < param_count; i++) {
		/* Build the $param token */
		char token[128];
		int rc = snprintf(token, sizeof(token), "$%s", param_names[i]);
		if (rc < 0 || (size_t)rc >= sizeof(token)) continue;

		char *next = substitute_param(result, token, param_values[i]);
		if (next) {
			free(result);
			result = next;
		}
	}

	return result;
}

/* --- AST cloning --- */

/* Deep-clone a MasqueValue. Allocates new strings. */
static MasqueValue clone_value(const MasqueValue *src) {
	MasqueValue dst = *src;
	switch (src->type) {
	case MASQUE_VAL_STRING:
		dst.as.s = src->as.s ? strdup(src->as.s) : NULL;
		break;
	case MASQUE_VAL_BINDING:
		if (src->as.binding.has_default &&
		    src->as.binding.default_type == MASQUE_VAL_STRING) {
			dst.as.binding.default_val.s =
				src->as.binding.default_val.s ?
				strdup(src->as.binding.default_val.s) : NULL;
		}
		break;
	default:
		break;
	}
	return dst;
}

/* --- Param substitution in AST --- */

/* Walk the cloned tree and substitute $param references in string values. */
static void substitute_in_tree(MasqueTree *tree,
                               const char **param_names,
                               const char **param_values,
                               uint32_t param_count) {
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		MasqueProperty *prop = &tree->props[i];

		if (prop->val.type == MASQUE_VAL_STRING && prop->val.as.s) {
			char *new_s = substitute_all_params(prop->val.as.s,
			                                    param_names, param_values,
			                                    param_count);
			if (new_s) {
				free(prop->val.as.s);
				prop->val.as.s = new_s;
			}
		}

		/* Also substitute in binding var_name and default strings */
		if (prop->val.type == MASQUE_VAL_BINDING) {
			/* Substitute $param in var_name */
			for (uint32_t j = 0; j < param_count; j++) {
				char token[128];
				int rc = snprintf(token, sizeof(token), "$%s", param_names[j]);
				if (rc < 0 || (size_t)rc >= sizeof(token)) continue;
				if (strcmp(prop->val.as.binding.var_name, token) == 0) {
					strncpy(prop->val.as.binding.var_name, param_values[j],
					        sizeof(prop->val.as.binding.var_name) - 1);
					prop->val.as.binding.var_name[sizeof(prop->val.as.binding.var_name) - 1] = '\0';
					break;
				}
			}
			/* Substitute $param in default string */
			if (prop->val.as.binding.has_default &&
			    prop->val.as.binding.default_type == MASQUE_VAL_STRING &&
			    prop->val.as.binding.default_val.s) {
				char *new_s = substitute_all_params(prop->val.as.binding.default_val.s,
				                                    param_names, param_values,
				                                    param_count);
				if (new_s) {
					free(prop->val.as.binding.default_val.s);
					prop->val.as.binding.default_val.s = new_s;
				}
			}
		}
	}
}

/* --- Splice expanded macro into main tree --- */

/* Splice a macro's expanded tree into the main tree, replacing the macro
 * call node at `call_node_idx`.
 *
 * The expanded tree's nodes/props/children are appended to the main tree
 * with remapped indices. The call node is replaced by the expanded root.
 *
 * Returns 0 on success, -1 on error. */
int macro_splice(MasqueTree *tree, uint32_t call_node_idx,
                 const MasqueTree *expanded) {
	if (!tree || !expanded || call_node_idx >= tree->node_count) return -1;
	if (expanded->node_count == 0) return 0;

	uint32_t node_offset = tree->node_count;
	uint32_t prop_offset = tree->prop_count;
	uint32_t child_offset = tree->child_count;

	/* Grow main tree arrays */
	uint32_t new_node_count = node_offset + expanded->node_count;
	uint32_t new_prop_count = prop_offset + expanded->prop_count;
	uint32_t new_child_count = child_offset + expanded->child_count;

	/* Nodes */
	MasqueNode *new_nodes = realloc(tree->nodes,
	                                new_node_count * sizeof(MasqueNode));
	if (!new_nodes) return -1;
	tree->nodes = new_nodes;

	/* Copy expanded nodes, remap their indices */
	for (uint32_t i = 0; i < expanded->node_count; i++) {
		MasqueNode *dst = &tree->nodes[node_offset + i];
		*dst = expanded->nodes[i];
		dst->node_id = MASQUE_NODE_UNASSIGNED;

		/* Remap child_start */
		if (dst->child_count > 0)
			dst->child_start += child_offset;

		/* Remap prop_start (approximate — will be corrected by filter) */
		if (dst->prop_count > 0)
			dst->prop_start += prop_offset;
	}
	tree->node_count = new_node_count;
	tree->node_cap = new_node_count;

	/* Children */
	uint32_t *new_children = realloc(tree->children,
	                                  new_child_count * sizeof(uint32_t));
	if (!new_children) return -1;
	tree->children = new_children;

	for (uint32_t i = 0; i < expanded->child_count; i++) {
		tree->children[child_offset + i] = expanded->children[i] + node_offset;
	}
	tree->child_count = new_child_count;
	tree->child_cap = new_child_count;

	/* Properties */
	MasqueProperty *new_props = realloc(tree->props,
	                                    new_prop_count * sizeof(MasqueProperty));
	if (!new_props) return -1;
	tree->props = new_props;

	for (uint32_t i = 0; i < expanded->prop_count; i++) {
		MasqueProperty *dst = &tree->props[prop_offset + i];
		*dst = expanded->props[i];
		/* Deep-clone string values */
		dst->val = clone_value(&expanded->props[i].val);
		/* Remap node_idx */
		dst->node_idx += node_offset;
	}
	tree->prop_count = new_prop_count;
	tree->prop_cap = new_prop_count;

	/* Replace the call node with the expanded root.
	 * The expanded root's children are now at node_offset + expanded->root_idx. */
	MasqueNode *call_node = &tree->nodes[call_node_idx];
	MasqueNode *expanded_root = &tree->nodes[node_offset + expanded->root_idx];

	/* Transfer expanded root's properties to call node */
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].node_idx == node_offset + expanded->root_idx)
			tree->props[i].node_idx = call_node_idx;
	}

	/* Update call_node's prop_start/prop_count to include the expanded properties.
	 * The expanded root's properties were appended at prop_offset..prop_offset+N.
	 * The call node's original props (PROP_NAME, PROP_PARAMS) will be zeroed below. */
	call_node->prop_start = prop_offset;
	call_node->prop_count = expanded->prop_count;

	/* Copy expanded root's children to call node */
	call_node->child_start = expanded_root->child_start;
	call_node->child_count = expanded_root->child_count;

	/* Copy expanded root's opcode (it should be a real widget, not WIDGET_MACRO) */
	call_node->opcode = expanded_root->opcode;

	/* Strip meta properties (PROP_NAME, PROP_PARAMS) from the call node.
	 * These were set by the parser for the unresolved macro call but are
	 * not valid on the expanded widget type. The expanded root's properties
	 * have already been remapped to point to this node. */
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].node_idx == call_node_idx &&
		    (tree->props[i].opcode == PROP_NAME || tree->props[i].opcode == PROP_PARAMS)) {
			tree->props[i].opcode = 0;
		}
	}

	/* Mark the expanded root node as unused (it's been absorbed) */
	expanded_root->opcode = WIDGET_END;
	expanded_root->child_count = 0;
	expanded_root->prop_count = 0;

	return 0;
}

/* --- Public API: expand a macro --- */

/* Expand a macro definition with the given param values.
 * Returns a new tree with params substituted. Caller frees with masque_tree_free().
 * Returns NULL on error. */
MasqueTree *macro_expand(const MacroDef *macro,
                         const char **param_values, uint32_t param_count) {
	if (!macro) return NULL;

	/* Deserialize the stored AST */
	MasqueTree *ast = macro_deserialize(macro->ast_data, macro->ast_size);
	if (!ast) return NULL;

	/* Build param name/value arrays */
	uint32_t count = macro->param_count;

	/* Substitute params in string values */
	if (param_values && count > 0) {
		uint32_t n = param_count < count ? param_count : count;
		substitute_in_tree(ast, (const char **)macro->param_names, param_values, n);
	}

	return ast;
}

/* Full expansion pipeline: look up macro, expand, splice into tree.
 * Returns 0 on success, -1 on error. */
int macro_expand_and_splice(MacroRegistry *registry,
                            MasqueTree *tree, uint32_t call_node_idx,
                            const char *macro_name,
                            const char **param_values, uint32_t param_count,
                            const char **expansion_stack, uint32_t stack_depth) {
	if (!registry || !tree || !macro_name) return -1;

	/* Cycle detection */
	for (uint32_t i = 0; i < stack_depth; i++) {
		if (strcmp(expansion_stack[i], macro_name) == 0) {
			log_error("cyclic macro expansion: %s", macro_name);
			return -1;
		}
	}

	if (stack_depth >= MACRO_MAX_DEPTH) {
		log_error("macro expansion depth exceeded (%u)", MACRO_MAX_DEPTH);
		return -1;
	}

	const MacroDef *def = macro_registry_lookup(registry, macro_name);
	if (!def) return -1;

	MasqueTree *expanded = macro_expand(def, param_values, param_count);
	if (!expanded) return -1;

	int rc = macro_splice(tree, call_node_idx, expanded);
	masque_tree_free(expanded);
	return rc;
}
