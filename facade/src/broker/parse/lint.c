/* lint.c */
/* Blueprint linting — static analysis checks beyond basic validation */
/* Returns warnings (not errors). Blueprint still works with warnings. */

#define _POSIX_C_SOURCE 200809L
#include "lint.h"
#include "opcodes.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>

/* Collect @key references from string properties */
typedef struct {
	char **keys;
	uint32_t count;
	uint32_t cap;
} KeyList;

static void keylist_add(KeyList *kl, const char *key) {
	for (uint32_t i = 0; i < kl->count; i++)
		if (strcmp(kl->keys[i], key) == 0) return;  /* dedup */
	if (kl->count >= kl->cap) {
		uint32_t cap = kl->cap ? kl->cap * 2 : 16;
		char **tmp = realloc(kl->keys, cap * sizeof(char *));
		if (!tmp) return;
		kl->keys = tmp;
		kl->cap = cap;
	}
	kl->keys[kl->count++] = strdup(key);
}

static void keylist_free(KeyList *kl) {
	for (uint32_t i = 0; i < kl->count; i++)
		free(kl->keys[i]);
	free(kl->keys);
}

/* Collect translation keys from Translate blocks */
static void collect_trans_keys(const FacadeTree *tree, uint32_t node_idx, KeyList *kl) {
	const FacadeNode *node = &tree->nodes[node_idx];
	if (node->opcode == WIDGET_TRANSLATE) {
		for (uint32_t i = 0; i < tree->prop_count; i++) {
			const FacadeProperty *p = &tree->props[i];
			/* Only @key entries — language() is a plain string, not compound */
			if (p->node_idx == node_idx && p->opcode == PROP_TRANSLATE_KEY &&
			    p->val.type == FACADE_VAL_STRING && p->val.as.s)
				keylist_add(kl, p->val.as.s);  /* compound: "key\0value" */
		}
	}
	for (uint32_t i = 0; i < node->child_count; i++)
		collect_trans_keys(tree, tree->children[node->child_start + i], kl);
}

/* Collect @key references from all string properties */
static void collect_at_refs(const FacadeTree *tree, uint32_t node_idx, KeyList *kl) {
	const FacadeNode *node = &tree->nodes[node_idx];
	if (node->opcode == WIDGET_TRANSLATE) return;  /* skip Translate blocks */

	for (uint32_t i = 0; i < tree->prop_count; i++) {
		const FacadeProperty *p = &tree->props[i];
		if (p->node_idx != node_idx || p->val.type != FACADE_VAL_STRING || !p->val.as.s)
			continue;
		const char *s = p->val.as.s;
		if (s[0] == '@' && s[1] != '\0')
			keylist_add(kl, s + 1);  /* skip leading @ */
	}
	for (uint32_t i = 0; i < node->child_count; i++)
		collect_at_refs(tree, tree->children[node->child_start + i], kl);
}

/* Check if widget type is interactive (should have tooltip) */
static int is_interactive(int32_t opcode) {
	switch (opcode) {
	case WIDGET_BUTTON:
	case WIDGET_ENTRY:
	case WIDGET_CHECKBOX:
	case WIDGET_RADIO:
	case WIDGET_COMBOBOX:
	case WIDGET_SLIDER:
	case WIDGET_STEPPER:
	case WIDGET_LINK:
	case WIDGET_FILEPICKER:
	case WIDGET_MENUITEM:
	case WIDGET_TOOLITEM:
		return 1;
	default:
		return 0;
	}
}

/* Check if a property exists on a node */
static int has_prop(const FacadeTree *tree, uint32_t node_idx, int32_t key) {
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].node_idx == node_idx && tree->props[i].opcode == key)
			return 1;
	}
	return 0;
}

/* Recursive lint walk */
static void lint_walk(const FacadeTree *tree, uint32_t node_idx, int depth,
                      FacadeErrorList *result, uint32_t *err_cap) {
	const FacadeNode *node = &tree->nodes[node_idx];

	/* L1: Deep nesting (warn at depth > 8) */
	if (depth > 8) {
		if (result->count >= *err_cap) {
			*err_cap = *err_cap ? *err_cap * 2 : 16;
			result->errors = realloc(result->errors, *err_cap * sizeof(FacadeError));
		}
		result->errors[result->count].line = node->line;
		result->errors[result->count].col = node->col;
		result->errors[result->count].msg = strdup("deep nesting (depth > 8), consider refactoring");
		result->count++;
	}

	/* L3: Interactive widget without tooltip */
	if (is_interactive(node->opcode) && !has_prop(tree, node_idx, PROP_TOOLTIP)) {
		if (result->count >= *err_cap) {
			*err_cap = *err_cap ? *err_cap * 2 : 16;
			result->errors = realloc(result->errors, *err_cap * sizeof(FacadeError));
		}
		result->errors[result->count].line = node->line;
		result->errors[result->count].col = node->col;
		result->errors[result->count].msg = strdup("interactive widget missing tooltip (accessibility)");
		result->count++;
	}

	/* L4: Image without alt_text */
	if (node->opcode == WIDGET_IMAGE && !has_prop(tree, node_idx, PROP_ALT_TEXT)) {
		if (result->count >= *err_cap) {
			*err_cap = *err_cap ? *err_cap * 2 : 16;
			result->errors = realloc(result->errors, *err_cap * sizeof(FacadeError));
		}
		result->errors[result->count].line = node->line;
		result->errors[result->count].col = node->col;
		result->errors[result->count].msg = strdup("image missing alt_text (accessibility)");
		result->count++;
	}

	/* Recurse */
	for (uint32_t i = 0; i < node->child_count; i++)
		lint_walk(tree, tree->children[node->child_start + i], depth + 1,
		          result, err_cap);
}

/* --- Public API --- */

FacadeErrorList facade_lint(const FacadeTree *tree, const char *source) {
	FacadeErrorList result = {NULL, 0};
	if (!tree) return result;

	uint32_t err_cap = 16;
	result.errors = malloc(err_cap * sizeof(FacadeError));

	/* L0: '=' signs in source suggest JSON/key=value thinking */
	if (source) {
		int line_num = 1;
		int col = 0;
		int in_string = 0;   /* inside "..." — '=' there is data, not syntax */
		for (const char *p = source; *p; p++) {
			col++;
			if (*p == '\n') { line_num++; col = 0; continue; }
			if (*p == '"') { in_string = !in_string; continue; }
			if (in_string) continue;
			if (*p == '=' && *(p+1) != '=' && *(p-1) != '!' && *(p-1) != '<' && *(p-1) != '>') {
				/* Skip if inside a Var[...] default("x=y") — those are legitimate */
				/* Simple heuristic: look back for "default(" or "Var[" */
				int skip = 0;
				if (p - 8 >= source) {
					const char *lookback = p - 8;
					if (strncmp(lookback, "default(", 8) == 0) skip = 1;
				}
				if (p - 4 >= source) {
					const char *lookback = p - 4;
					if (strncmp(lookback, "Var[", 4) == 0) skip = 1;
				}
				if (!skip) {
					if (result.count >= err_cap) {
						err_cap *= 2;
						result.errors = realloc(result.errors, err_cap * sizeof(FacadeError));
					}
					char eqmsg[128];
					snprintf(eqmsg, sizeof(eqmsg),
					         " '=' found — Facade uses property(\"value\") not property = value");
					result.errors[result.count].line = line_num;
					result.errors[result.count].col = col;
					result.errors[result.count].msg = strdup(eqmsg);
					result.count++;
				}
			}
		}
	}

	/* Walk tree for structural warnings */
	lint_walk(tree, tree->root_idx, 0, &result, &err_cap);

	/* L5: @key references without matching Translate[] entry */
	KeyList trans_keys = {0};
	KeyList at_refs = {0};
	collect_trans_keys(tree, tree->root_idx, &trans_keys);
	collect_at_refs(tree, tree->root_idx, &at_refs);

	for (uint32_t i = 0; i < at_refs.count; i++) {
		int found = 0;
		for (uint32_t j = 0; j < trans_keys.count; j++) {
			if (strcmp(at_refs.keys[i], trans_keys.keys[j]) == 0) {
				found = 1;
				break;
			}
		}
		if (!found) {
			if (result.count >= err_cap) {
				err_cap *= 2;
				result.errors = realloc(result.errors, err_cap * sizeof(FacadeError));
			}
			/* Find the node that references this key for line info */
			result.errors[result.count].line = 0;
			result.errors[result.count].col = 0;
			char msg[256];
			snprintf(msg, sizeof(msg), "@%s referenced but not defined in Translate[]",
			         at_refs.keys[i]);
			result.errors[result.count].msg = strdup(msg);
			result.count++;
		}
	}

	/* L6: Translate[] keys never referenced */
	for (uint32_t i = 0; i < trans_keys.count; i++) {
		int found = 0;
		for (uint32_t j = 0; j < at_refs.count; j++) {
			if (strcmp(trans_keys.keys[i], at_refs.keys[j]) == 0) {
				found = 1;
				break;
			}
		}
		if (!found) {
			if (result.count >= err_cap) {
				err_cap *= 2;
				result.errors = realloc(result.errors, err_cap * sizeof(FacadeError));
			}
			char msg[256];
			snprintf(msg, sizeof(msg), "Translate key '%s' defined but never referenced",
			         trans_keys.keys[i]);
			result.errors[result.count].line = 0;
			result.errors[result.count].col = 0;
			result.errors[result.count].msg = strdup(msg);
			result.count++;
		}
	}

	keylist_free(&trans_keys);
	keylist_free(&at_refs);
	return result;
}

/* --- Blueprint stats (density report; not a warning) --- */

static void stats_walk(const FacadeTree *tree, uint32_t node_idx, int depth,
                       FacadeBlueprintStats *out) {
	const FacadeNode *node = &tree->nodes[node_idx];

	if (node->opcode > 0) {
		out->widgets++;
		if (node->opcode == WIDGET_WINDOW || node->opcode == WIDGET_DIALOG)
			out->windows++;
		/* Busiest = most direct children among runtime widgets.
		 * Meta (opcode <= 0) is compile-time and never emitted. */
		if (node->child_count > out->busiest_children) {
			out->busiest_children = node->child_count;
			out->busiest_opcode = node->opcode;
			out->busiest_line = node->line;
			out->busiest_col = node->col;
		}
	}
	if (depth > (int)out->max_depth)
		out->max_depth = (uint32_t)depth;

	for (uint32_t i = 0; i < node->child_count; i++)
		stats_walk(tree, tree->children[node->child_start + i], depth + 1, out);
}

void facade_blueprint_stats(const FacadeTree *tree, FacadeBlueprintStats *out) {
	if (!out) return;
	memset(out, 0, sizeof(*out));
	if (!tree) return;
	out->props = tree->prop_count;
	stats_walk(tree, tree->root_idx, 1, out);
}
