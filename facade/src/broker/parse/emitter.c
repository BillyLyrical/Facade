/* emitter.c */
/* Pass 3: Emit binary layout stream from validated AST */

#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Value type tags and widget opcodes — canonical definitions in opcodes.h */

/* OPS logging helpers */
static const char *ops_val_name(int type) {
	switch (type) {
	case 0: return "END";
	case 1: return "STRING";
	case 2: return "INT";
	case 3: return "FLOAT";
	case 4: return "BOOL";
	case -1: return "BIND_STR";
	case -2: return "BIND_INT";
	case -3: return "BIND_FLOAT";
	case -4: return "BIND_BOOL";
	default: return "?";
	}
}

static void log_ops_emit_node(uint32_t idx, int32_t opcode, uint32_t depth,
                               uint32_t pos, uint32_t children, uint32_t props) {
	log_ops("Emit [%u] widget=%d depth=%u pos=%u children=%u props=%u",
	        idx, opcode, depth, pos, children, props);
}

static void log_ops_emit_prop(int32_t key, int type, const char *val) {
	log_ops("Emit   prop key=%d %s%s%s", key, ops_val_name(type),
	        val ? "='" : "", val ? val : "");
}

static void log_ops_emit_child(uint32_t parent_idx, int32_t parent_op,
                                uint32_t child_num, uint32_t child_idx) {
	log_ops("Emit [%u] widget=%d child[%u]=%u", parent_idx, parent_op, child_num, child_idx);
}

static void log_ops_emit_done(uint32_t idx, int32_t opcode, uint32_t bytes) {
	log_ops("Emit [%u] widget=%d emitted=%u bytes", idx, opcode, bytes);
}

typedef struct {
	uint8_t *data;
	uint32_t size;
	uint32_t cap;
} Buf;

static void buf_init(Buf *b) { b->data = NULL; b->size = 0; b->cap = 0; }

static void buf_write(Buf *b, const void *src, uint32_t len) {
	if (b->size + len > b->cap) {
		uint32_t cap = b->cap ? b->cap * 2 : 256;
		while (cap < b->size + len) cap *= 2;
		uint8_t *tmp = realloc(b->data, cap);
		if (!tmp) return;
		b->data = tmp;
		b->cap = cap;
	}
	memcpy(b->data + b->size, src, len);
	b->size += len;
}

static void buf_write_i32(Buf *b, int32_t v) {
	uint8_t le[4];
	le[0] = (uint8_t)(v & 0xFF);
	le[1] = (uint8_t)((v >> 8) & 0xFF);
	le[2] = (uint8_t)((v >> 16) & 0xFF);
	le[3] = (uint8_t)((v >> 24) & 0xFF);
	buf_write(b, le, 4);
}

static void buf_write_i64(Buf *b, int64_t v) {
	uint8_t le[8];
	for (int i = 0; i < 8; i++)
		le[i] = (uint8_t)((v >> (i * 8)) & 0xFF);
	buf_write(b, le, 8);
}

static void buf_write_f64(Buf *b, double v) {
	int64_t raw;
	memcpy(&raw, &v, 8);
	buf_write_i64(b, raw);
}

static void buf_write_tag(Buf *b, int8_t tag) {
	buf_write(b, &tag, 1);
}

static void buf_write_string(Buf *b, const char *s) {
	if (!s) s = "";
	uint32_t len = (uint32_t)strlen(s);
	buf_write(b, s, len);
	buf_write(b, "\0", 1);
}

/* --- Write a single property --- */

static void write_property(Buf *b, const FacadeProperty *prop) {
	buf_write_i32(b, -prop->opcode);

	char val_buf[64] = {0};

	switch (prop->val.type) {
	case FACADE_VAL_INT:
		buf_write_tag(b, TAG_INT);
		buf_write_i64(b, prop->val.as.i);
		snprintf(val_buf, sizeof(val_buf), "%lld", (long long)prop->val.as.i);
		break;
	case FACADE_VAL_FLOAT:
		buf_write_tag(b, TAG_FLOAT);
		buf_write_f64(b, prop->val.as.f);
		snprintf(val_buf, sizeof(val_buf), "%f", prop->val.as.f);
		break;
	case FACADE_VAL_BOOL:
		buf_write_tag(b, TAG_BOOL);
		buf_write(b, &prop->val.as.b, 1);
		snprintf(val_buf, sizeof(val_buf), "%d", prop->val.as.b);
		break;
	case FACADE_VAL_STRING:
		buf_write_tag(b, TAG_STRING);
		buf_write_string(b, prop->val.as.s);
		snprintf(val_buf, sizeof(val_buf), "'%s'", prop->val.as.s ? prop->val.as.s : "");
		break;
	case FACADE_VAL_BINDING:
		/* Bind tag is the binding's value type. The default's type is
		 * the only type evidence in the declaration; without one the
		 * type is unknown and we keep TAG_BIND_STRING. */
		{
			int8_t bind_tag = TAG_BIND_STRING;
			switch (prop->val.as.binding.default_type) {
			case FACADE_VAL_STRING: bind_tag = TAG_BIND_STRING; break;
			case FACADE_VAL_INT:    bind_tag = TAG_BIND_INT;    break;
			case FACADE_VAL_FLOAT:  bind_tag = TAG_BIND_FLOAT;  break;
			case FACADE_VAL_BOOL:   bind_tag = TAG_BIND_BOOL;   break;
			default: break;
			}
			buf_write_tag(b, bind_tag);
		}
		buf_write_string(b, prop->val.as.binding.var_name);
		snprintf(val_buf, sizeof(val_buf), "var='%s'", prop->val.as.binding.var_name);
		if (prop->val.as.binding.has_default) {
			switch (prop->val.as.binding.default_type) {
			case FACADE_VAL_STRING:
				buf_write_tag(b, TAG_STRING);
				buf_write_string(b, prop->val.as.binding.default_val.s);
				break;
			case FACADE_VAL_INT:
				buf_write_tag(b, TAG_INT);
				buf_write_i64(b, prop->val.as.binding.default_val.i);
				break;
			case FACADE_VAL_FLOAT:
				buf_write_tag(b, TAG_FLOAT);
				buf_write_f64(b, prop->val.as.binding.default_val.f);
				break;
			case FACADE_VAL_BOOL:
				buf_write_tag(b, TAG_BOOL);
				buf_write(b, &prop->val.as.binding.default_val.b, 1);
				break;
			default:
				buf_write_tag(b, TAG_END);
				break;
			}
		} else {
			buf_write_tag(b, TAG_END);
		}
		break;
	default:
		buf_write_tag(b, TAG_END);
		break;
	}

	log_ops_emit_prop(prop->opcode, prop->val.type, val_buf[0] ? val_buf : NULL);
}

/* --- Write a node and its descendants (pre-order) --- */

static void write_node(Buf *b, const FacadeTree *tree, uint32_t node_idx, uint32_t depth) {
	const FacadeNode *node = &tree->nodes[node_idx];

	/* Meta widgets have different emission semantics:
	 * - Blueprint (-1): skip node, emit children (runtime widgets only)
	 * - Macro (-2): should not exist at emission (resolved at parse time)
	 * - Translate (-3): skip entirely (properties collected by translate pass)
	 * - WIDGET_END (0): ghost node from macro expansion — skip, emit children
	 * In practice, all non-positive opcodes are stripped — emit children for safety.
	 */
	if (node->opcode <= 0) {
		log_ops("Emit [%u] META(%d) depth=%u (skip, emit %u children)", node_idx, node->opcode, depth, node->child_count);
		for (uint32_t i = 0; i < node->child_count; i++)
			write_node(b, tree, tree->children[node->child_start + i], depth + 1);
		return;
	}

	/* Widget opcode */
	uint32_t emit_pos = b->size;
	buf_write_i32(b, node->opcode);

	log_info("Emit [%u] widget=%d depth=%u pos=%u children=%u child_start=%u",
	        node_idx, node->opcode, depth, emit_pos, node->child_count, node->child_start);

	/* Properties */
	uint32_t prop_count = 0;
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].node_idx == node_idx && tree->props[i].opcode != 0) {
			write_property(b, &tree->props[i]);
			prop_count++;
		}
	}

	/* Children */
	for (uint32_t i = 0; i < node->child_count; i++) {
		uint32_t child_idx = tree->children[node->child_start + i];
		log_ops("Emit [%u] widget=%d child[%u]=%u", node_idx, node->opcode, i, child_idx);
		write_node(b, tree, child_idx, depth + 1);
	}

	/* Terminator */
	buf_write_i32(b, 0);

	log_ops("Emit [%u] widget=%d DONE pos=%u emitted=%u bytes", node_idx, node->opcode, emit_pos, b->size - emit_pos);
}

/* --- Public API --- */

FacadeStream facade_emit(FacadeTree *tree) {
	FacadeStream result = {NULL, 0};
	if (!tree || tree->node_count == 0) return result;

	Buf body;
	buf_init(&body);

	/* Skip to first real widget (WIDGET_END or meta at root) */
	uint32_t root = tree->root_idx;
	log_debug("Emit: initial root=%u opcode=%d", root, root < tree->node_count ? tree->nodes[root].opcode : -1);
	while (root < tree->node_count && tree->nodes[root].opcode <= 0) {
		log_debug("Emit: skipping WIDGET_END node %u, child_count=%u", root, tree->nodes[root].child_count);
		if (tree->nodes[root].child_count > 0)
			root = tree->children[tree->nodes[root].child_start];
		else
			break;
	}

	log_debug("Emit start root_idx=%u node_count=%u opcode=%d", root, tree->node_count, tree->nodes[root].opcode);
	write_node(&body, tree, root, 0);
	log_debug("Emit done total=%u bytes root_opcode=%d", body.size, tree->nodes[root].opcode);

	/* Dump bytes around corruption point (offset ~200-260) */
	for (uint32_t i = 190; i < body.size && i < 260; i += 4) {
		int32_t val;
		memcpy(&val, body.data + i, 4);
		log_debug("  emit[%u] = %d (0x%08x)", i, val, (uint32_t)val);
	}

	result.bytes = body.data;
	result.size = body.size;
	return result;
}

void facade_stream_free(FacadeStream stream) {
	free(stream.bytes);
}
