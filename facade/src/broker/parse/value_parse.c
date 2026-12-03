/* value_parse.c */
/* Value parsing: strings, numbers, bools, @key, $param, Var bindings. */
/* #include'd into parser.c — not a separate compilation unit. */

static void parse_string_literal(Parser *p, FacadeValue *out) {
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

	out->type = FACADE_VAL_STRING;
	out->as.s = malloc(len + 1);
	if (!out->as.s) { parser_error(p, "out of memory"); return; }
	memcpy(out->as.s, p->scanner.source + start, len);
	out->as.s[len] = '\0';
}

static void parse_number(Parser *p, FacadeValue *out) {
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
		out->type = FACADE_VAL_FLOAT;
		out->as.f = strtod(buf, NULL);
	} else {
		out->type = FACADE_VAL_INT;
		out->as.i = strtoll(buf, NULL, 10);
	}
}

static int parse_var_ref(Parser *p, FacadeValue *out) {
	scanner_skip_ws(&p->scanner);
	if (scanner_peek(&p->scanner) != '[') {
		parser_error(p, "expected '[' after Var");
		return 0;
	}
	scanner_advance(&p->scanner);

	char var_name[64] = {0};
	FacadeValue default_val = {0};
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

		FacadeValue val = {0};
		if (!parse_value(p, &val)) return 0;

		scanner_skip_ws(&p->scanner);
		if (scanner_peek(&p->scanner) != ')') {
			parser_error(p, "expected ')' after property value in Var");
			return 0;
		}
		scanner_advance(&p->scanner);

		if (strcmp(prop_name, "bind") == 0 && val.type == FACADE_VAL_STRING) {
			strncpy(var_name, val.as.s, sizeof(var_name) - 1);
			free(val.as.s);
		} else if (strcmp(prop_name, "default") == 0) {
			default_val = val;
			has_default = 1;
		} else {
			if (val.type == FACADE_VAL_STRING && val.as.s) free(val.as.s);
		}
	}

	if (scanner_peek(&p->scanner) != ']') {
		parser_error(p, "unterminated Var widget (expected ']')");
		return 0;
	}
	scanner_advance(&p->scanner);

	out->type = FACADE_VAL_BINDING;
	strncpy(out->as.binding.var_name, var_name, sizeof(out->as.binding.var_name) - 1);
	out->as.binding.has_default = has_default;
	out->as.binding.default_type = default_val.type;
	if (has_default) {
		switch (default_val.type) {
		case FACADE_VAL_STRING: out->as.binding.default_val.s = default_val.as.s; break;
		case FACADE_VAL_INT:    out->as.binding.default_val.i = default_val.as.i; break;
		case FACADE_VAL_FLOAT:  out->as.binding.default_val.f = default_val.as.f; break;
		case FACADE_VAL_BOOL:   out->as.binding.default_val.b = default_val.as.b; break;
		default: break;
		}
	}

	return 1;
}

static int parse_value(Parser *p, FacadeValue *out) {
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

		if (len == 4 && strcmp(word, "true") == 0) {
			scanner_skip_ws(&p->scanner);
			out->type = FACADE_VAL_BOOL;
			out->as.b = 1;
		} else if (len == 5 && strcmp(word, "false") == 0) {
			scanner_skip_ws(&p->scanner);
			out->type = FACADE_VAL_BOOL;
			out->as.b = 0;
		} else if (len == 3 && strcmp(word, "Var") == 0) {
			scanner_skip_ws(&p->scanner);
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
			out->type = FACADE_VAL_STRING;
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
		out->type = FACADE_VAL_STRING;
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
		out->type = FACADE_VAL_STRING;
		out->as.s = s;
		return 1;
	} else {
		parser_error(p, "expected value (string, number, bool)");
		return 0;
	}
}
