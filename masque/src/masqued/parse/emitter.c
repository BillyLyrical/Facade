/* emitter.c */
/* Pass 3: Emit binary layout stream from validated AST */

#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* Value type tags (from generated opcodes.h) */
#ifndef TAG_END
#define TAG_END          0
#endif
#ifndef TAG_STRING
#define TAG_STRING       1
#endif
#ifndef TAG_INT
#define TAG_INT          2
#endif
#ifndef TAG_FLOAT
#define TAG_FLOAT        3
#endif
#ifndef TAG_BOOL
#define TAG_BOOL         4
#endif
#ifndef TAG_BIND_STRING
#define TAG_BIND_STRING -1
#endif

/* Widget opcodes */
#ifndef WIDGET_BLUEPRINT
#define WIDGET_BLUEPRINT -1
#endif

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

static void write_property(Buf *b, const MasqueProperty *prop) {
	buf_write_i32(b, -prop->opcode);

	switch (prop->val.type) {
	case MASQUE_VAL_INT:
		buf_write_tag(b, TAG_INT);
		buf_write_i64(b, prop->val.as.i);
		break;
	case MASQUE_VAL_FLOAT:
		buf_write_tag(b, TAG_FLOAT);
		buf_write_f64(b, prop->val.as.f);
		break;
	case MASQUE_VAL_BOOL:
		buf_write_tag(b, TAG_BOOL);
		buf_write(b, &prop->val.as.b, 1);
		break;
	case MASQUE_VAL_STRING:
		buf_write_tag(b, TAG_STRING);
		buf_write_string(b, prop->val.as.s);
		break;
	case MASQUE_VAL_BINDING:
		buf_write_tag(b, TAG_BIND_STRING);
		buf_write_string(b, prop->val.as.binding.var_name);
		if (prop->val.as.binding.has_default) {
			switch (prop->val.as.binding.default_type) {
			case MASQUE_VAL_STRING:
				buf_write_tag(b, TAG_STRING);
				buf_write_string(b, prop->val.as.binding.default_val.s);
				break;
			case MASQUE_VAL_INT:
				buf_write_tag(b, TAG_INT);
				buf_write_i64(b, prop->val.as.binding.default_val.i);
				break;
			case MASQUE_VAL_FLOAT:
				buf_write_tag(b, TAG_FLOAT);
				buf_write_f64(b, prop->val.as.binding.default_val.f);
				break;
			case MASQUE_VAL_BOOL:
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
}

/* --- Write a node and its descendants (pre-order) --- */

static void write_node(Buf *b, const MasqueTree *tree, uint32_t node_idx) {
	const MasqueNode *node = &tree->nodes[node_idx];

	/* Blueprint is compile-time only — skip it, emit children */
	if (node->opcode == WIDGET_BLUEPRINT) {
		for (uint32_t i = 0; i < node->child_count; i++)
			write_node(b, tree, tree->children[node->child_start + i]);
		return;
	}

	/* Widget opcode */
	buf_write_i32(b, node->opcode);

	/* Properties */
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		if (tree->props[i].node_idx == node_idx)
			write_property(b, &tree->props[i]);
	}

	/* Children */
	for (uint32_t i = 0; i < node->child_count; i++)
		write_node(b, tree, tree->children[node->child_start + i]);

	/* Terminator */
	buf_write_i32(b, 0);
}

/* --- Public API --- */

MasqueStream masque_emit(MasqueTree *tree) {
	MasqueStream result = {NULL, 0};
	if (!tree || tree->node_count == 0) return result;

	Buf body;
	buf_init(&body);
	write_node(&body, tree, tree->root_idx);

	result.bytes = body.data;
	result.size = body.size;
	return result;
}

void masque_stream_free(MasqueStream stream) {
	free(stream.bytes);
}
