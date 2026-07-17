/* property_parse.c */
/* Property parsing: key(value) with ~ concatenation, @key translate entries. */
/* #include'd into parser.c — not a separate compilation unit. */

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
		static char errmsg[128];
		snprintf(errmsg, sizeof(errmsg), "unknown property '%s'", name_buf);
		parser_error(p, errmsg);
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
