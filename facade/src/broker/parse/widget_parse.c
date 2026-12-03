/* widget_parse.c */
/* Widget parsing: Name[ property | child ]* */
/* #include'd into parser.c — not a separate compilation unit. */
/* Macro[...] is parsed as a regular meta widget. Expansion happens */
/* in a separate pass (macro_expand_pass.c). */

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

	/* Unknown widget — produce WIDGET_UNRESOLVED node for expansion pass */
	if (wopcode == 0) {
		wopcode = WIDGET_UNRESOLVED;
	}

	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != '[') {
		parser_error(p, "expected '[' after widget name");
		return UINT32_MAX;
	}
	scanner_advance(&p->scanner);

	uint32_t node_idx = tree_add_node(p);
	if (node_idx == UINT32_MAX) return UINT32_MAX;
	FacadeNode *node = &p->tree.nodes[node_idx];
	node->opcode = wopcode;
	node->line = line;
	node->col = col;

	/* For unresolved nodes, store the widget name so expansion can look it up */
	if (wopcode == WIDGET_UNRESOLVED) {
		uint32_t pidx = tree_add_prop(p);
		if (pidx == UINT32_MAX) return UINT32_MAX;
		FacadeProperty *prop = &p->tree.props[pidx];
		prop->opcode = PROP_NAME;
		prop->val.type = FACADE_VAL_STRING;
		prop->val.as.s = strdup(name_buf);
		prop->line = line;
		prop->col = col;
		prop->node_idx = node_idx;
		node->prop_start = pidx;
		node->prop_count = 1;
	}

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
		} else if (c == '$') {
			/* Macro instantiation param: $name(value) */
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

			FacadeValue val = {0};
			if (!parse_value(p, &val)) return UINT32_MAX;

			scanner_skip_ws(&p->scanner);
			if (scanner_peek(&p->scanner) != ')') {
				parser_error(p, "expected ')' after param value");
				if (val.type == FACADE_VAL_STRING && val.as.s) free(val.as.s);
				return UINT32_MAX;
			}
			scanner_advance(&p->scanner);

			/* Store as property with PROP_PARAMS opcode */
			uint32_t pidx = tree_add_prop(p);
			if (pidx == UINT32_MAX) return UINT32_MAX;
			FacadeProperty *prop = &p->tree.props[pidx];
			prop->opcode = PROP_PARAMS;
			prop->val = val;
			prop->line = p->scanner.line;
			prop->col = p->scanner.col;
			prop->node_idx = node_idx;

			FacadeNode *nd = &p->tree.nodes[node_idx];
			if (nd->prop_count == 0)
				nd->prop_start = pidx;
			nd->prop_count++;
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
		FacadeTree *t = &p->tree;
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
