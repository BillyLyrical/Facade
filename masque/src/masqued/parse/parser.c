/* parser.c */
/* Recursive descent parser for .masque syntax */
/* Pass 1: syntax + inline macro expansion. */

#include "parser.h"
#include "opcodes.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#include "scanner.c"

extern int32_t masque_lookup_widget(const char *str, size_t len);
extern int32_t masque_lookup_property(const char *str, size_t len);

/* --- Expansion stack (cycle detection) --- */

#define MAX_EXPANSION_DEPTH 32

typedef struct {
	const char *names[MAX_EXPANSION_DEPTH];
	uint32_t    count;
} ExpansionStack;

/* --- Parser context --- */

typedef struct {
	MasqueTree       tree;
	Scanner          scanner;
	const char      *err_msg;
	int              err_line;
	int              err_col;
	int              has_error;
	MacroRegistry   *macros;           /* file-scoped macro registry */
	ExpansionStack   expansion_stack;  /* cycle detection */
} Parser;

/* --- Forward declarations --- */

static uint32_t parse_widget(Parser *p);
static int      parse_property(Parser *p, uint32_t node_idx);
static int      parse_value(Parser *p, MasqueValue *out);
static void     parser_error(Parser *p, const char *msg);
static void     masque_tree_clear(MasqueTree *tree);

/* --- Macro parsing & expansion (macro_parse.c) --- */

#include "macro_parse.c"

/* --- Error --- */

static void parser_error(Parser *p, const char *msg) {
	if (p->has_error) return;
	p->has_error = 1;
	p->err_msg = msg;
	p->err_line = p->scanner.line;
	p->err_col = p->scanner.col;
	log_debug("parse error: %s at %d:%d", msg, p->scanner.line, p->scanner.col);
}

/* --- Tree growth --- */

static uint32_t tree_add_node(Parser *p) {
	MasqueTree *t = &p->tree;
	if (t->node_count >= t->node_cap) {
		uint32_t cap = t->node_cap ? t->node_cap * 2 : 16;
		MasqueNode *tmp = realloc(t->nodes, cap * sizeof(MasqueNode));
		if (!tmp) { parser_error(p, "out of memory"); return UINT32_MAX; }
		t->nodes = tmp;
		t->node_cap = cap;
	}
	uint32_t idx = t->node_count++;
	memset(&t->nodes[idx], 0, sizeof(MasqueNode));
	t->nodes[idx].node_id = MASQUE_NODE_UNASSIGNED;
	return idx;
}

static uint32_t tree_add_prop(Parser *p) {
	MasqueTree *t = &p->tree;
	if (t->prop_count >= t->prop_cap) {
		uint32_t cap = t->prop_cap ? t->prop_cap * 2 : 16;
		MasqueProperty *tmp = realloc(t->props, cap * sizeof(MasqueProperty));
		if (!tmp) { parser_error(p, "out of memory"); return UINT32_MAX; }
		t->props = tmp;
		t->prop_cap = cap;
	}
	return t->prop_count++;
}

static uint32_t tree_add_child_idx(Parser *p) {
	MasqueTree *t = &p->tree;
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
	return masque_lookup_widget(name, (size_t)len);
}

static int32_t resolve_property(const char *name, int len) {
	return masque_lookup_property(name, (size_t)len);
}

/* --- Value parsing --- */

static void parse_string_literal(Parser *p, MasqueValue *out) {
	scanner_advance(&p->scanner); /* consume '"' */
	int start = p->scanner.pos;
	int len = 0;
	while (scanner_peek(&p->scanner) != '\0' && scanner_peek(&p->scanner) != '"') {
		if (scanner_peek(&p->scanner) == '\\') scanner_advance(&p->scanner);
		scanner_advance(&p->scanner);
		len++;
	}
	if (scanner_peek(&p->scanner) == '\0') {
		parser_error(p, "unterminated string");
		return;
	}
	scanner_advance(&p->scanner); /* consume closing '"' */

	out->type = MASQUE_VAL_STRING;
	out->as.s = malloc(len + 1);
	if (!out->as.s) { parser_error(p, "out of memory"); return; }
	memcpy(out->as.s, p->scanner.source + start, len);
	out->as.s[len] = '\0';
}

static void parse_number(Parser *p, MasqueValue *out) {
	char buf[64];
	int len = 0;
	int has_dot = 0;

	if (scanner_peek(&p->scanner) == '-')
		buf[len++] = scanner_advance(&p->scanner);

	while (len < 63 && isdigit((unsigned char)scanner_peek(&p->scanner)))
		buf[len++] = scanner_advance(&p->scanner);

	if (len < 63 && scanner_peek(&p->scanner) == '.') {
		has_dot = 1;
		buf[len++] = scanner_advance(&p->scanner);
		while (len < 63 && isdigit((unsigned char)scanner_peek(&p->scanner)))
			buf[len++] = scanner_advance(&p->scanner);
	}
	buf[len] = '\0';

	if (has_dot) {
		out->type = MASQUE_VAL_FLOAT;
		out->as.f = strtod(buf, NULL);
	} else {
		out->type = MASQUE_VAL_INT;
		out->as.i = strtoll(buf, NULL, 10);
	}
}

static int parse_var_ref(Parser *p, MasqueValue *out) {
	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != '[') {
		parser_error(p, "expected '[' after Var");
		return 0;
	}
	scanner_advance(&p->scanner);

	char var_name[64] = {0};
	MasqueValue default_val = {0};
	int has_default = 0;

	while (scanner_peek(&p->scanner) != '\0' && scanner_peek(&p->scanner) != ']') {
		scanner_skip_ws(&p->scanner);
		char c = scanner_peek(&p->scanner);
		if (c == ']' || c == '\0') break;

		char prop_name[64];
		int prop_len = 0;
		while (prop_len < 63 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
			prop_name[prop_len++] = scanner_advance(&p->scanner);
		prop_name[prop_len] = '\0';

		scanner_skip_ws(&p->scanner);
		if (scanner_peek(&p->scanner) != '(') {
			parser_error(p, "expected '(' after property name in Var");
			return 0;
		}
		scanner_advance(&p->scanner);
		scanner_skip_ws(&p->scanner);

		MasqueValue val = {0};
		if (!parse_value(p, &val)) return 0;

		scanner_skip_ws(&p->scanner);
		if (scanner_peek(&p->scanner) != ')') {
			parser_error(p, "expected ')' after property value in Var");
			return 0;
		}
		scanner_advance(&p->scanner);

		if (strcmp(prop_name, "bind") == 0 && val.type == MASQUE_VAL_STRING) {
			strncpy(var_name, val.as.s, sizeof(var_name) - 1);
			free(val.as.s);
		} else if (strcmp(prop_name, "default") == 0) {
			default_val = val;
			has_default = 1;
		} else {
			if (val.type == MASQUE_VAL_STRING && val.as.s) free(val.as.s);
		}
	}

	if (scanner_peek(&p->scanner) != ']') {
		parser_error(p, "unterminated Var widget (expected ']')");
		return 0;
	}
	scanner_advance(&p->scanner);

	out->type = MASQUE_VAL_BINDING;
	strncpy(out->as.binding.var_name, var_name, sizeof(out->as.binding.var_name) - 1);
	out->as.binding.has_default = has_default;
	out->as.binding.default_type = default_val.type;
	if (has_default) {
		switch (default_val.type) {
		case MASQUE_VAL_STRING: out->as.binding.default_val.s = default_val.as.s; break;
		case MASQUE_VAL_INT:    out->as.binding.default_val.i = default_val.as.i; break;
		case MASQUE_VAL_FLOAT:  out->as.binding.default_val.f = default_val.as.f; break;
		case MASQUE_VAL_BOOL:   out->as.binding.default_val.b = default_val.as.b; break;
		default: break;
		}
	}

	return 1;
}

static int parse_value(Parser *p, MasqueValue *out) {
	char c = scanner_peek(&p->scanner);
	if (c == '"') {
		parse_string_literal(p, out);
		return !p->has_error;
	} else if (isdigit((unsigned char)c) || c == '-') {
		parse_number(p, out);
		return 1;
	} else if (isalpha((unsigned char)c)) {
		char word[8];
		int len = 0;
		while (len < 7 && isalpha((unsigned char)scanner_peek(&p->scanner)))
			word[len++] = scanner_advance(&p->scanner);
		word[len] = '\0';
		scanner_skip_ws(&p->scanner);

		if (len == 4 && strcmp(word, "true") == 0) {
			out->type = MASQUE_VAL_BOOL;
			out->as.b = 1;
		} else if (len == 5 && strcmp(word, "false") == 0) {
			out->type = MASQUE_VAL_BOOL;
			out->as.b = 0;
		} else if (len == 3 && strcmp(word, "Var") == 0) {
			return parse_var_ref(p, out);
		} else {
			/* Unquoted string: read until ')' or ']' */
			char buf[256];
			int blen = len;
			memcpy(buf, word, len);
			while (blen < 255 && scanner_peek(&p->scanner) != '\0' &&
			       scanner_peek(&p->scanner) != ')' && scanner_peek(&p->scanner) != ']')
				buf[blen++] = scanner_advance(&p->scanner);
			buf[blen] = '\0';
			out->type = MASQUE_VAL_STRING;
			out->as.s = malloc(blen + 1);
			if (!out->as.s) { parser_error(p, "out of memory"); return 0; }
			memcpy(out->as.s, buf, blen + 1);
		}
		return 1;
	} else if (c == '@') {
		/* Translation key reference: @key_name */
		scanner_advance(&p->scanner);
		char key[128];
		int klen = 0;
		while (klen < 127 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
			key[klen++] = scanner_advance(&p->scanner);
		key[klen] = '\0';
		if (klen == 0) {
			parser_error(p, "expected key name after @");
			return 0;
		}
		char *s = malloc(klen + 2);
		if (!s) { parser_error(p, "out of memory"); return 0; }
		s[0] = '@';
		memcpy(s + 1, key, klen + 1);
		out->type = MASQUE_VAL_STRING;
		out->as.s = s;
		return 1;
	} else if (c == '$') {
		/* Macro param reference: $param_name */
		scanner_advance(&p->scanner);
		char param[128];
		int plen = 0;
		while (plen < 127 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
			param[plen++] = scanner_advance(&p->scanner);
		param[plen] = '\0';
		if (plen == 0) {
			parser_error(p, "expected param name after $");
			return 0;
		}
		char *s = malloc(plen + 2);
		if (!s) { parser_error(p, "out of memory"); return 0; }
		s[0] = '$';
		memcpy(s + 1, param, plen + 1);
		out->type = MASQUE_VAL_STRING;
		out->as.s = s;
		return 1;
	} else {
		parser_error(p, "expected value (string, number, bool)");
		return 0;
	}
}

/* --- Property parsing --- */

static int parse_property(Parser *p, uint32_t node_idx) {
	int line = p->scanner.line;
	int col = p->scanner.col;

	char name_buf[64];
	int len = 0;
	while (len < 63 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
		name_buf[len++] = scanner_advance(&p->scanner);
	name_buf[len] = '\0';

	if (len == 0) {
		parser_error(p, "expected property name");
		return 0;
	}

	int32_t key = resolve_property(name_buf, len);
	if (key == 0) {
		parser_error(p, "unknown property");
		return 0;
	}

	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != '(') {
		parser_error(p, "expected '(' after property name");
		return 0;
	}
	scanner_advance(&p->scanner);
	scanner_skip_ws(&p->scanner);

	MasqueValue val = {0};
	if (!parse_value(p, &val)) return 0;

	/* Handle ~ concatenation: "prefix" ~ $param ~ "suffix" */
	while (!p->has_error) {
		scanner_skip_ws(&p->scanner);
		if (scanner_peek(&p->scanner) != '~') break;
		scanner_advance(&p->scanner); /* consume ~ */
		scanner_skip_ws(&p->scanner);

		MasqueValue rhs = {0};
		if (!parse_value(p, &rhs)) {
			if (val.type == MASQUE_VAL_STRING && val.as.s) free(val.as.s);
			return 0;
		}

		/* Concatenate: both must be strings */
		if (val.type == MASQUE_VAL_STRING && rhs.type == MASQUE_VAL_STRING &&
		    val.as.s && rhs.as.s) {
			size_t l1 = strlen(val.as.s);
			size_t l2 = strlen(rhs.as.s);
			char *joined = malloc(l1 + l2 + 1);
			if (joined) {
				memcpy(joined, val.as.s, l1);
				memcpy(joined + l1, rhs.as.s, l2 + 1);
			}
			free(val.as.s);
			free(rhs.as.s);
			val.as.s = joined;
		} else {
			/* Non-string concat — keep lhs, free rhs */
			if (rhs.type == MASQUE_VAL_STRING && rhs.as.s) free(rhs.as.s);
		}
	}

	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != ')') {
		parser_error(p, "expected ')' after property value");
		if (val.type == MASQUE_VAL_STRING && val.as.s) free(val.as.s);
		return 0;
	}
	scanner_advance(&p->scanner);

	uint32_t pidx = tree_add_prop(p);
	if (pidx == UINT32_MAX) return 0;
	MasqueProperty *prop = &p->tree.props[pidx];
	prop->opcode = key;
	prop->val = val;
	prop->line = line;
	prop->col = col;
	prop->node_idx = node_idx;

	/* Var[ bind("name") ] — convert string to binding type */
	MasqueNode *node = &p->tree.nodes[node_idx];
	if (node->opcode == WIDGET_VAR && key == PROP_BIND &&
	    val.type == MASQUE_VAL_STRING && val.as.s) {
		prop->val.type = MASQUE_VAL_BINDING;
		strncpy(prop->val.as.binding.var_name, val.as.s,
		        sizeof(prop->val.as.binding.var_name) - 1);
		prop->val.as.binding.var_name[sizeof(prop->val.as.binding.var_name) - 1] = '\0';
		prop->val.as.binding.has_default = 0;
	}

	if (node->prop_count == 0)
		node->prop_start = pidx;
	node->prop_count++;

	return !p->has_error;
}

/* --- Translate property parsing --- */

static int parse_translate_property(Parser *p, uint32_t node_idx) {
	int line = p->scanner.line;
	int col = p->scanner.col;

	char name_buf[64];
	int len = 0;
	while (len < 63 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
		name_buf[len++] = scanner_advance(&p->scanner);
	name_buf[len] = '\0';

	if (len == 0) {
		parser_error(p, "expected translate key name after @");
		return 0;
	}

	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != '(') {
		parser_error(p, "expected '(' after translate key");
		return 0;
	}
	scanner_advance(&p->scanner);
	scanner_skip_ws(&p->scanner);

	MasqueValue val = {0};
	if (!parse_value(p, &val)) return 0;
	if (val.type != MASQUE_VAL_STRING || !val.as.s) {
		parser_error(p, "translate value must be a string");
		return 0;
	}

	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != ')') {
		parser_error(p, "expected ')' after translate value");
		return 0;
	}
	scanner_advance(&p->scanner);

	const char *value = val.as.s;
	int vlen = (int)strlen(value);
	char *compound = malloc(len + 1 + vlen + 1);
	if (!compound) {
		free((char *)value);
		parser_error(p, "out of memory");
		return 0;
	}
	memcpy(compound, name_buf, len);
	compound[len] = '\0';
	memcpy(compound + len + 1, value, vlen + 1);
	free((char *)value);

	uint32_t pidx = tree_add_prop(p);
	if (pidx == UINT32_MAX) { free(compound); return 0; }
	MasqueProperty *prop = &p->tree.props[pidx];
	prop->opcode = PROP_TRANSLATE_KEY;
	prop->val.type = MASQUE_VAL_STRING;
	prop->val.as.s = compound;
	prop->line = line;
	prop->col = col;
	prop->node_idx = node_idx;

	MasqueNode *node = &p->tree.nodes[node_idx];
	if (node->prop_count == 0)
		node->prop_start = pidx;
	node->prop_count++;

	return !p->has_error;
}

/* --- Widget parsing --- */

static uint32_t parse_widget(Parser *p) {
	int line = p->scanner.line;
	int col = p->scanner.col;

	char name_buf[64];
	int len = 0;
	if (!isupper((unsigned char)scanner_peek(&p->scanner))) {
		parser_error(p, "expected widget name (uppercase letter)");
		return UINT32_MAX;
	}
	name_buf[len++] = scanner_advance(&p->scanner);
	while (len < 63 && isalpha((unsigned char)scanner_peek(&p->scanner)))
		name_buf[len++] = scanner_advance(&p->scanner);
	name_buf[len] = '\0';

	int32_t wopcode = resolve_widget(name_buf, len);

	/* Handle Macro definition */
	if (wopcode == WIDGET_MACRO) {
		scanner_skip_ws(&p->scanner);
		if (scanner_peek(&p->scanner) != '[') {
			parser_error(p, "expected '[' after Macro");
			return UINT32_MAX;
		}
		scanner_advance(&p->scanner);
		if (!parse_macro_definition(p)) return UINT32_MAX;
		uint32_t node_idx = tree_add_node(p);
		if (node_idx == UINT32_MAX) return UINT32_MAX;
		p->tree.nodes[node_idx].opcode = WIDGET_MACRO;
		p->tree.nodes[node_idx].line = line;
		p->tree.nodes[node_idx].col = col;
		return node_idx;
	}

	/* Handle unknown widget — check macro registry */
	if (wopcode == 0) {
		if (p->macros) {
			const MacroDef *def = macro_registry_lookup(p->macros, name_buf);
			if (def) {
				scanner_skip_ws(&p->scanner);
				if (scanner_peek(&p->scanner) != '[') {
					parser_error(p, "expected '[' after macro name");
					return UINT32_MAX;
				}
				scanner_advance(&p->scanner);

				const char *param_values[16];
				uint32_t param_count = 0;

				while (scanner_peek(&p->scanner) != '\0' && scanner_peek(&p->scanner) != ']') {
					scanner_skip_ws(&p->scanner);
					char c = scanner_peek(&p->scanner);
					if (c == ']' || c == '\0') break;

					if (c == '$') {
						/* $name(value) — macro param assignment */
						scanner_advance(&p->scanner); /* consume $ */
						char pname[64];
						int plen = 0;
						while (plen < 63 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
							pname[plen++] = scanner_advance(&p->scanner);
						pname[plen] = '\0';
						if (plen == 0) {
							parser_error(p, "expected param name after $");
							return UINT32_MAX;
						}

						scanner_skip_ws(&p->scanner);
						if (scanner_peek(&p->scanner) != '(') {
							parser_error(p, "expected '(' after $param name");
							return UINT32_MAX;
						}
						scanner_advance(&p->scanner);
						scanner_skip_ws(&p->scanner);

						MasqueValue val = {0};
						if (!parse_value(p, &val)) return UINT32_MAX;

						scanner_skip_ws(&p->scanner);
						if (scanner_peek(&p->scanner) != ')') {
							parser_error(p, "expected ')' after param value");
							if (val.type == MASQUE_VAL_STRING && val.as.s) free(val.as.s);
							return UINT32_MAX;
						}
						scanner_advance(&p->scanner);

						if (param_count < 16) {
							if (val.type == MASQUE_VAL_STRING && val.as.s) {
								param_values[param_count++] = val.as.s;
							} else {
								param_values[param_count++] = "";
							}
						}
					} else {
						parser_error(p, "expected $param in macro instantiation");
						return UINT32_MAX;
					}
				}

				if (scanner_peek(&p->scanner) != ']') {
					parser_error(p, "unterminated macro instantiation (expected ']')");
					return UINT32_MAX;
				}
				scanner_advance(&p->scanner);

				uint32_t result = expand_macro_call(p, def, param_values, param_count);

				for (uint32_t i = 0; i < param_count; i++) {
					if (param_values[i] && param_values[i][0] != '\0')
						free((char *)param_values[i]);
				}

				return result;
			}
		}
		parser_error(p, "unknown widget");
		return UINT32_MAX;
	}

	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != '[') {
		parser_error(p, "expected '[' after widget name");
		return UINT32_MAX;
	}
	scanner_advance(&p->scanner);

	uint32_t node_idx = tree_add_node(p);
	if (node_idx == UINT32_MAX) return UINT32_MAX;
	MasqueNode *node = &p->tree.nodes[node_idx];
	node->opcode = wopcode;
	node->line = line;
	node->col = col;

	/* Parse children and properties until ']' */
	uint32_t child_indices[64];
	uint32_t num_children = 0;
	while (scanner_peek(&p->scanner) != '\0' && scanner_peek(&p->scanner) != ']') {
		scanner_skip_ws(&p->scanner);
		char c = scanner_peek(&p->scanner);
		if (c == ']' || c == '\0') break;

		if (isupper((unsigned char)c)) {
			uint32_t child_idx = parse_widget(p);
			if (child_idx == UINT32_MAX) return UINT32_MAX;

			if (num_children < 64)
				child_indices[num_children++] = child_idx;
		} else if (c == '@') {
			scanner_advance(&p->scanner);
			if (!parse_translate_property(p, node_idx)) return UINT32_MAX;
		} else if (islower((unsigned char)c)) {
			if (!parse_property(p, node_idx)) return UINT32_MAX;
		} else {
			parser_error(p, "unexpected character in widget body");
			return UINT32_MAX;
		}
	}

	/* Write children contiguously */
	if (num_children > 0) {
		uint32_t ci = tree_add_child_idx(p);
		if (ci == UINT32_MAX) return UINT32_MAX;
		MasqueTree *t = &p->tree;
		uint32_t need = ci + num_children;
		if (need > t->child_cap) {
			uint32_t cap = t->child_cap ? t->child_cap * 2 : 16;
			while (cap < need) cap *= 2;
			uint32_t *tmp = realloc(t->children, cap * sizeof(uint32_t));
			if (!tmp) { parser_error(p, "out of memory"); return UINT32_MAX; }
			t->children = tmp;
			t->child_cap = cap;
		}
		node = &p->tree.nodes[node_idx];
		node->child_start = ci;
		node->child_count = num_children;
		for (uint32_t j = 0; j < num_children; j++) {
			t->children[ci + j] = child_indices[j];
		}
		t->child_count = need;
	}

	if (scanner_peek(&p->scanner) != ']') {
		parser_error(p, "unterminated widget (expected ']')");
		return UINT32_MAX;
	}
	scanner_advance(&p->scanner);

	return node_idx;
}

/* --- Public API --- */

static void masque_tree_clear(MasqueTree *tree) {
	if (!tree) return;
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].val.type == MASQUE_VAL_STRING && tree->props[i].val.as.s)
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

MasqueTree *masque_parse(const char *source, const char **err_msg, int *err_line, int *err_col) {
	Parser p;
	memset(&p, 0, sizeof(Parser));
	p.scanner = scanner_init(source);
	p.macros = macro_registry_new();

	scanner_skip_ws(&p.scanner);
	uint32_t root_idx = parse_widget(&p);
	if (root_idx == UINT32_MAX) {
		if (err_msg) *err_msg = p.err_msg;
		if (err_line) *err_line = p.err_line;
		if (err_col) *err_col = p.err_col;
		masque_tree_clear(&p.tree);
		macro_registry_free(p.macros);
		return NULL;
	}
	p.tree.root_idx = root_idx;

	while (!p.has_error) {
		scanner_skip_ws(&p.scanner);
		char c = scanner_peek(&p.scanner);
		if (c == '\0') break;
		if (!isupper((unsigned char)c)) break;
		uint32_t sib_idx = parse_widget(&p);
		if (sib_idx == UINT32_MAX) break;
		uint32_t ci = tree_add_child_idx(&p);
		if (ci == UINT32_MAX) break;
		p.tree.children[ci] = sib_idx;
		MasqueNode *root = &p.tree.nodes[root_idx];
		if (root->child_count == 0)
			root->child_start = ci;
		root->child_count++;
	}

	/* Compact children array */
	{
		uint32_t *new_children = malloc(p.tree.child_count * sizeof(uint32_t));
		if (new_children) {
			uint32_t wpos = 0;
			for (uint32_t i = 0; i < p.tree.node_count; i++) {
				MasqueNode *n = &p.tree.nodes[i];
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
		if (err_msg) *err_msg = p.err_msg;
		if (err_line) *err_line = p.err_line;
		if (err_col) *err_col = p.err_col;
		masque_tree_clear(&p.tree);
		macro_registry_free(p.macros);
		return NULL;
	}

	MasqueTree *result = malloc(sizeof(MasqueTree));
	if (!result) {
		masque_tree_clear(&p.tree);
		macro_registry_free(p.macros);
		if (err_msg) *err_msg = "out of memory";
		return NULL;
	}
	*result = p.tree;
	macro_registry_free(p.macros);
	return result;
}

void masque_tree_free(MasqueTree *tree) {
	if (!tree) return;
	masque_tree_clear(tree);
	free(tree);
}
