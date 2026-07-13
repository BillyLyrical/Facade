/* macro_parse.c */
/* Macro definition parsing and expansion — #include'd into parser.c */
/* Not a separate compilation unit. */

/* --- Macro definition parsing --- */
/* Parse Macro[ name(...) params(...) Layout[...] ] and register it. */
/* The Layout subtree is parsed into a separate tree, serialized, */
/* and stored in the registry. The Macro node is NOT added to the main tree. */

static int parse_macro_definition(Parser *p) {
	char macro_name[64] = {0};
	char params_str[256] = {0};
	MasqueTree *layout_tree = NULL;

	/* Parse properties and Layout child */
	while (scanner_peek(&p->scanner) != '\0' && scanner_peek(&p->scanner) != ']') {
		scanner_skip_ws(&p->scanner);
		char c = scanner_peek(&p->scanner);
		if (c == ']' || c == '\0') break;

		if (islower((unsigned char)c)) {
			/* Property: name, params, etc. */
			char prop_name[64];
			int prop_len = 0;
			while (prop_len < 63 && (isalnum((unsigned char)scanner_peek(&p->scanner)) || scanner_peek(&p->scanner) == '_'))
				prop_name[prop_len++] = scanner_advance(&p->scanner);
			prop_name[prop_len] = '\0';

			scanner_skip_ws(&p->scanner);
			if (scanner_peek(&p->scanner) != '(') {
				parser_error(p, "expected '(' after property name in Macro");
				return 0;
			}
			scanner_advance(&p->scanner);
			scanner_skip_ws(&p->scanner);

			if (strcmp(prop_name, "name") == 0) {
				MasqueValue val = {0};
				if (!parse_value(p, &val)) return 0;
				if (val.type == MASQUE_VAL_STRING && val.as.s) {
					strncpy(macro_name, val.as.s, sizeof(macro_name) - 1);
					free(val.as.s);
				}
			} else if (strcmp(prop_name, "params") == 0) {
				/* Read raw text until ')' — space-separated param names */
				int plen = 0;
				while (plen < 255 && scanner_peek(&p->scanner) != '\0' &&
				       scanner_peek(&p->scanner) != ')') {
					params_str[plen++] = scanner_advance(&p->scanner);
				}
				params_str[plen] = '\0';
			} else {
				MasqueValue val = {0};
				if (!parse_value(p, &val)) return 0;
				if (val.type == MASQUE_VAL_STRING && val.as.s) free(val.as.s);
			}

			scanner_skip_ws(&p->scanner);
			if (scanner_peek(&p->scanner) != ')') {
				parser_error(p, "expected ')' after property value in Macro");
				return 0;
			}
			scanner_advance(&p->scanner);

		} else if (isupper((unsigned char)c)) {
			/* Child widget: should be Layout[...] */
			char wname[64];
			int wlen = 0;
			wname[wlen++] = scanner_advance(&p->scanner);
			while (wlen < 63 && isalpha((unsigned char)scanner_peek(&p->scanner)))
				wname[wlen++] = scanner_advance(&p->scanner);
			wname[wlen] = '\0';
			(void)wname;

			scanner_skip_ws(&p->scanner);
			if (scanner_peek(&p->scanner) != '[') {
				parser_error(p, "expected '[' after widget name in Macro");
				return 0;
			}
			scanner_advance(&p->scanner);

			/* Parse the Layout body into a temporary tree */
			layout_tree = calloc(1, sizeof(MasqueTree));
			if (!layout_tree) { parser_error(p, "out of memory"); return 0; }

			uint32_t layout_children[64];
			uint32_t layout_num_children = 0;

			while (scanner_peek(&p->scanner) != '\0' && scanner_peek(&p->scanner) != ']') {
				scanner_skip_ws(&p->scanner);
				char lc = scanner_peek(&p->scanner);
				if (lc == ']' || lc == '\0') break;

				if (isupper((unsigned char)lc)) {
					/* Parse widget into layout_tree via tree swap */
					MasqueTree saved = p->tree;
					memset(&p->tree, 0, sizeof(MasqueTree));

					uint32_t child_idx = parse_widget(p);

					MasqueTree expanded = p->tree;
					p->tree = saved;

					if (child_idx == UINT32_MAX) {
						masque_tree_clear(&expanded);
						free(layout_tree);
						return 0;
					}

					/* Append expanded nodes/props/children to layout_tree */
					uint32_t node_offset = layout_tree->node_count;
					uint32_t prop_offset = layout_tree->prop_count;
					uint32_t child_offset = layout_tree->child_count;

					layout_tree->nodes = realloc(layout_tree->nodes,
					    (node_offset + expanded.node_count) * sizeof(MasqueNode));
					memcpy(layout_tree->nodes + node_offset, expanded.nodes,
					       expanded.node_count * sizeof(MasqueNode));
					layout_tree->node_count += expanded.node_count;

					for (uint32_t i = 0; i < expanded.node_count; i++) {
						MasqueNode *n = &layout_tree->nodes[node_offset + i];
						if (n->child_count > 0) n->child_start += child_offset;
						if (n->prop_count > 0) n->prop_start += prop_offset;
					}

					layout_tree->props = realloc(layout_tree->props,
					    (prop_offset + expanded.prop_count) * sizeof(MasqueProperty));
					memcpy(layout_tree->props + prop_offset, expanded.props,
					       expanded.prop_count * sizeof(MasqueProperty));
					layout_tree->prop_count += expanded.prop_count;

					for (uint32_t i = 0; i < expanded.prop_count; i++)
						layout_tree->props[prop_offset + i].node_idx += node_offset;

					layout_tree->children = realloc(layout_tree->children,
					    (child_offset + expanded.child_count) * sizeof(uint32_t));
					memcpy(layout_tree->children + child_offset, expanded.children,
					       expanded.child_count * sizeof(uint32_t));
					layout_tree->child_count += expanded.child_count;

					for (uint32_t i = 0; i < expanded.child_count; i++)
						layout_tree->children[child_offset + i] += node_offset;

					if (layout_num_children < 64)
						layout_children[layout_num_children++] = node_offset + child_idx;

					free(expanded.nodes);
					free(expanded.props);
					free(expanded.children);

				} else if (islower((unsigned char)lc)) {
					if (!parse_property(p, 0)) {
						free(layout_tree);
						return 0;
					}
				} else {
					parser_error(p, "unexpected character in Layout body");
					free(layout_tree);
					return 0;
				}
			}

			/* Set up layout_tree root.
			 * If Layout has exactly one child, that child IS the root —
			 * its children are already set by parse_widget.
			 * If Layout has multiple children, wrap them under node 0. */
			if (layout_tree->node_count > 0) {
				layout_tree->root_idx = 0;
				if (layout_num_children > 1) {
					/* Multiple top-level children: node 0 becomes a container */
					MasqueNode *root = &layout_tree->nodes[0];
					root->child_start = layout_tree->child_count;
					root->child_count = layout_num_children;
					layout_tree->children = realloc(layout_tree->children,
					    (layout_tree->child_count + layout_num_children) * sizeof(uint32_t));
					for (uint32_t i = 0; i < layout_num_children; i++)
						layout_tree->children[layout_tree->child_count + i] = layout_children[i];
					layout_tree->child_count += layout_num_children;
				}
				/* Single child: root_idx = 0, children already set by parse_widget */
			}

			if (scanner_peek(&p->scanner) != ']') {
				parser_error(p, "unterminated Layout (expected ']')");
				masque_tree_free(layout_tree);
				return 0;
			}
			scanner_advance(&p->scanner);

		} else {
			parser_error(p, "unexpected character in Macro body");
			return 0;
		}
	}

	if (macro_name[0] == '\0') {
		parser_error(p, "Macro missing name() property");
		if (layout_tree) masque_tree_free(layout_tree);
		return 0;
	}

	/* Parse params string into array */
	const char *param_names[16];
	uint32_t param_count = 0;
	if (params_str[0] != '\0') {
		char *tok = strtok(params_str, " ");
		while (tok && param_count < 16) {
			param_names[param_count++] = tok;
			tok = strtok(NULL, " ");
		}
	}

	/* Serialize and register */
	if (layout_tree && layout_tree->node_count > 0) {
		if (macro_registry_add(p->macros, macro_name, param_names,
		                       param_count, layout_tree) != 0) {
			parser_error(p, "failed to register macro");
			masque_tree_free(layout_tree);
			return 0;
		}
		masque_tree_free(layout_tree);
	} else {
		macro_registry_add(p->macros, macro_name, param_names, param_count, NULL);
	}

	/* Consume closing ] of Macro[...] */
	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != ']') {
		parser_error(p, "unterminated Macro (expected ']')");
		return 0;
	}
	scanner_advance(&p->scanner);

	log_debug("parsed inline macro '%s' with %u params", macro_name, param_count);
	return 1;
}

/* --- Macro expansion --- */
/* Expand a macro call: clone AST, substitute params, append to tree. */
/* Returns root index of expanded subtree, or UINT32_MAX on error. */

static uint32_t expand_macro_call(Parser *p, const MacroDef *def,
                                   const char **param_values,
                                   uint32_t param_count) {
	for (uint32_t i = 0; i < p->expansion_stack.count; i++) {
		if (strcmp(p->expansion_stack.names[i], def->name) == 0) {
			parser_error(p, "cyclic macro expansion");
			return UINT32_MAX;
		}
	}
	if (p->expansion_stack.count >= MAX_EXPANSION_DEPTH) {
		parser_error(p, "macro expansion depth exceeded");
		return UINT32_MAX;
	}

	p->expansion_stack.names[p->expansion_stack.count++] = def->name;

	MasqueTree *expanded = macro_expand(def, param_values, param_count);
	if (!expanded) {
		parser_error(p, "macro expansion failed");
		p->expansion_stack.count--;
		return UINT32_MAX;
	}

	/* Append expanded tree to main tree */
	uint32_t node_offset = p->tree.node_count;
	uint32_t prop_offset = p->tree.prop_count;
	uint32_t child_offset = p->tree.child_count;
	uint32_t expanded_root = expanded->root_idx;

	if (expanded->node_count > 0) {
		p->tree.nodes = realloc(p->tree.nodes,
		    (node_offset + expanded->node_count) * sizeof(MasqueNode));
		memcpy(p->tree.nodes + node_offset, expanded->nodes,
		       expanded->node_count * sizeof(MasqueNode));
		p->tree.node_count += expanded->node_count;
		p->tree.node_cap = p->tree.node_count;
	}

	if (expanded->prop_count > 0) {
		p->tree.props = realloc(p->tree.props,
		    (prop_offset + expanded->prop_count) * sizeof(MasqueProperty));
		memcpy(p->tree.props + prop_offset, expanded->props,
		       expanded->prop_count * sizeof(MasqueProperty));
		p->tree.prop_count += expanded->prop_count;
		p->tree.prop_cap = p->tree.prop_count;
	}

	if (expanded->child_count > 0) {
		p->tree.children = realloc(p->tree.children,
		    (child_offset + expanded->child_count) * sizeof(uint32_t));
		memcpy(p->tree.children + child_offset, expanded->children,
		       expanded->child_count * sizeof(uint32_t));
		p->tree.child_count += expanded->child_count;
		p->tree.child_cap = p->tree.child_count;
	}

	for (uint32_t i = 0; i < expanded->node_count; i++) {
		MasqueNode *n = &p->tree.nodes[node_offset + i];
		n->node_id = MASQUE_NODE_UNASSIGNED;
		if (n->child_count > 0) n->child_start += child_offset;
		if (n->prop_count > 0) n->prop_start += prop_offset;
	}

	for (uint32_t i = 0; i < expanded->prop_count; i++)
		p->tree.props[prop_offset + i].node_idx += node_offset;

	/* Ownership of string values transfers to main tree.
	 * Null out expanded tree's string pointers so masque_tree_free
	 * doesn't free them — the main tree now owns them. */
	for (uint32_t i = 0; i < expanded->prop_count; i++) {
		MasqueProperty *ep = &expanded->props[i];
		if (ep->val.type == MASQUE_VAL_STRING) {
			ep->val.as.s = NULL;
		} else if (ep->val.type == MASQUE_VAL_BINDING &&
		           ep->val.as.binding.has_default &&
		           ep->val.as.binding.default_type == MASQUE_VAL_STRING) {
			ep->val.as.binding.default_val.s = NULL;
		}
	}

	for (uint32_t i = 0; i < expanded->child_count; i++)
		p->tree.children[child_offset + i] += node_offset;

	uint32_t result = node_offset + expanded_root;
	masque_tree_free(expanded);

	p->expansion_stack.count--;
	return result;
}
