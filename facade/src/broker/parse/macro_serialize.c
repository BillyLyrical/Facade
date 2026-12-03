/* macro_serialize.c */
/* Serialize/deserialize FacadeTree fragments for DB storage. */
/* Native layout — no byte-order conversion (same machine). */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Helpers --- */

static void write_u32(uint8_t *buf, uint32_t v) {
	memcpy(buf, &v, 4);
}

static uint32_t read_u32(const uint8_t *buf) {
	uint32_t v;
	memcpy(&v, buf, 4);
	return v;
}

/* --- Serialize --- */

/* Compute serialized size for a value */
static size_t value_serialized_size(const FacadeValue *val) {
	size_t sz = 4; /* val_type */
	switch (val->type) {
	case FACADE_VAL_STRING:
		sz += 4 + (val->as.s ? strlen(val->as.s) : 0);
		break;
	case FACADE_VAL_INT:    sz += 8; break;
	case FACADE_VAL_FLOAT:  sz += 8; break;
	case FACADE_VAL_BOOL:   sz += 1; break;
	case FACADE_VAL_BINDING:
		sz += 64; /* var_name */
		sz += 4;  /* has_default */
		sz += 4;  /* default_type */
		if (val->as.binding.has_default) {
			switch (val->as.binding.default_type) {
			case FACADE_VAL_STRING:
				sz += 4 + (val->as.binding.default_val.s ?
				           strlen(val->as.binding.default_val.s) : 0);
				break;
			case FACADE_VAL_INT:   sz += 8; break;
			case FACADE_VAL_FLOAT: sz += 8; break;
			case FACADE_VAL_BOOL:  sz += 1; break;
			default: break;
			}
		}
		break;
	default: break;
	}
	return sz;
}

/* Write a value to buffer, return bytes written */
static size_t write_value(uint8_t *buf, const FacadeValue *val) {
	uint8_t *p = buf;

	int32_t type = (int32_t)val->type;
	memcpy(p, &type, 4); p += 4;

	switch (val->type) {
	case FACADE_VAL_STRING: {
		uint32_t len = val->as.s ? (uint32_t)strlen(val->as.s) : 0;
		write_u32(p, len); p += 4;
		if (len > 0) { memcpy(p, val->as.s, len); p += len; }
		break;
	}
	case FACADE_VAL_INT:
		memcpy(p, &val->as.i, 8); p += 8;
		break;
	case FACADE_VAL_FLOAT:
		memcpy(p, &val->as.f, 8); p += 8;
		break;
	case FACADE_VAL_BOOL:
		*p++ = val->as.b;
		break;
	case FACADE_VAL_BINDING:
		memcpy(p, val->as.binding.var_name, 64); p += 64;
		memcpy(p, &val->as.binding.has_default, 4); p += 4;
		{
			int32_t dt = (int32_t)val->as.binding.default_type;
			memcpy(p, &dt, 4); p += 4;
		}
		if (val->as.binding.has_default) {
			switch (val->as.binding.default_type) {
			case FACADE_VAL_STRING: {
				const char *s = val->as.binding.default_val.s;
				uint32_t len = s ? (uint32_t)strlen(s) : 0;
				write_u32(p, len); p += 4;
				if (len > 0) { memcpy(p, s, len); p += len; }
				break;
			}
			case FACADE_VAL_INT:
				memcpy(p, &val->as.binding.default_val.i, 8); p += 8;
				break;
			case FACADE_VAL_FLOAT:
				memcpy(p, &val->as.binding.default_val.f, 8); p += 8;
				break;
			case FACADE_VAL_BOOL:
				*p++ = val->as.binding.default_val.b;
				break;
			default: break;
			}
		}
		break;
	default: break;
	}

	return (size_t)(p - buf);
}

/* Serialize an AST fragment to a heap-allocated buffer.
 * Returns NULL on failure. Caller must free(*out_size > 0 ? result : NULL). */
uint8_t *macro_serialize(const FacadeTree *tree, uint32_t *out_size) {
	if (!tree || !out_size) return NULL;

	/* Compute total size */
	size_t sz = 12; /* header: 3 x u32 */
	sz += tree->node_count * sizeof(FacadeNode);
	sz += tree->child_count * sizeof(uint32_t);

	/* Props: each has fixed header + variable value */
	for (uint32_t i = 0; i < tree->prop_count; i++)
		sz += 16 + value_serialized_size(&tree->props[i].val); /* opcode,line,col,node_idx + value */

	uint8_t *buf = malloc(sz);
	if (!buf) return NULL;

	uint8_t *p = buf;

	/* Header */
	write_u32(p, tree->node_count); p += 4;
	write_u32(p, tree->prop_count); p += 4;
	write_u32(p, tree->child_count); p += 4;

	/* Nodes */
	size_t nodes_sz = tree->node_count * sizeof(FacadeNode);
	memcpy(p, tree->nodes, nodes_sz); p += nodes_sz;

	/* Children */
	size_t children_sz = tree->child_count * sizeof(uint32_t);
	memcpy(p, tree->children, children_sz); p += children_sz;

	/* Properties */
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		const FacadeProperty *prop = &tree->props[i];
		memcpy(p, &prop->opcode, 4); p += 4;
		memcpy(p, &prop->line, 4); p += 4;
		memcpy(p, &prop->col, 4); p += 4;
		memcpy(p, &prop->node_idx, 4); p += 4;
		p += write_value(p, &prop->val);
	}

	*out_size = (uint32_t)(p - buf);
	return buf;
}

/* --- Deserialize --- */

/* Read a value from buffer, return bytes consumed.
 * Allocates strings — caller must free them via facade_tree_free or manually. */
static size_t read_value(const uint8_t *buf, FacadeValue *out) {
	const uint8_t *p = buf;
	memset(out, 0, sizeof(FacadeValue));

	int32_t type;
	memcpy(&type, p, 4); p += 4;
	out->type = (facade_val_type_t)type;

	switch (out->type) {
	case FACADE_VAL_STRING: {
		uint32_t len = read_u32(p); p += 4;
		if (len > 0) {
			out->as.s = malloc(len + 1);
			if (out->as.s) {
				memcpy(out->as.s, p, len);
				out->as.s[len] = '\0';
			}
			p += len;
		}
		break;
	}
	case FACADE_VAL_INT:
		memcpy(&out->as.i, p, 8); p += 8;
		break;
	case FACADE_VAL_FLOAT:
		memcpy(&out->as.f, p, 8); p += 8;
		break;
	case FACADE_VAL_BOOL:
		out->as.b = *p++;
		break;
	case FACADE_VAL_BINDING:
		memcpy(out->as.binding.var_name, p, 64); p += 64;
		memcpy(&out->as.binding.has_default, p, 4); p += 4;
		{
			int32_t dt;
			memcpy(&dt, p, 4); p += 4;
			out->as.binding.default_type = (facade_val_type_t)dt;
		}
		if (out->as.binding.has_default) {
			switch (out->as.binding.default_type) {
			case FACADE_VAL_STRING: {
				uint32_t len = read_u32(p); p += 4;
				if (len > 0) {
					out->as.binding.default_val.s = malloc(len + 1);
					if (out->as.binding.default_val.s) {
						memcpy(out->as.binding.default_val.s, p, len);
						out->as.binding.default_val.s[len] = '\0';
					}
					p += len;
				}
				break;
			}
			case FACADE_VAL_INT:
				memcpy(&out->as.binding.default_val.i, p, 8); p += 8;
				break;
			case FACADE_VAL_FLOAT:
				memcpy(&out->as.binding.default_val.f, p, 8); p += 8;
				break;
			case FACADE_VAL_BOOL:
				out->as.binding.default_val.b = *p++;
				break;
			default: break;
			}
		}
		break;
	default: break;
	}

	return (size_t)(p - buf);
}

/* Deserialize bytes back to a FacadeTree.
 * Returns NULL on failure. Caller must free with facade_tree_free(). */
FacadeTree *macro_deserialize(const uint8_t *data, uint32_t size) {
	if (!data || size < 12) return NULL;

	const uint8_t *p = data;

	uint32_t node_count = read_u32(p); p += 4;
	uint32_t prop_count = read_u32(p); p += 4;
	uint32_t child_count = read_u32(p); p += 4;

	/* Validate sizes */
	size_t need = 12
	    + (size_t)node_count * sizeof(FacadeNode)
	    + (size_t)child_count * sizeof(uint32_t);
	if (need > size) return NULL;

	FacadeTree *tree = calloc(1, sizeof(FacadeTree));
	if (!tree) return NULL;

	/* Nodes */
	if (node_count > 0) {
		tree->nodes = malloc(node_count * sizeof(FacadeNode));
		if (!tree->nodes) { facade_tree_free(tree); return NULL; }
		memcpy(tree->nodes, p, node_count * sizeof(FacadeNode));
		p += node_count * sizeof(FacadeNode);
	}
	tree->node_count = node_count;
	tree->node_cap = node_count;

	/* Children */
	if (child_count > 0) {
		tree->children = malloc(child_count * sizeof(uint32_t));
		if (!tree->children) { facade_tree_free(tree); return NULL; }
		memcpy(tree->children, p, child_count * sizeof(uint32_t));
		p += child_count * sizeof(uint32_t);
	}
	tree->child_count = child_count;
	tree->child_cap = child_count;

	/* Properties */
	if (prop_count > 0) {
		tree->props = malloc(prop_count * sizeof(FacadeProperty));
		if (!tree->props) { facade_tree_free(tree); return NULL; }
		for (uint32_t i = 0; i < prop_count; i++) {
			FacadeProperty *prop = &tree->props[i];
			memcpy(&prop->opcode, p, 4); p += 4;
			memcpy(&prop->line, p, 4); p += 4;
			memcpy(&prop->col, p, 4); p += 4;
			memcpy(&prop->node_idx, p, 4); p += 4;
			p += read_value(p, &prop->val);
		}
	}
	tree->prop_count = prop_count;
	tree->prop_cap = prop_count;

	/* Set root to first node if exists */
	tree->root_idx = (node_count > 0) ? 0 : 0;

	return tree;
}
