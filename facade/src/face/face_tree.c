/* face_tree.c */
/* Widget tree parser — stages binary tree for face dispatch table */

#include "face_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Prop opcodes (mirrors opcodes.h) */
#define PROP_TEXT      2
#define PROP_OPTIONS   24
#define PROP_VALUE     23
#define PROP_CHECKED   22
#define PROP_URI       34
#define PROP_SELECTED  41

/* Widget opcodes (mirrors opcodes.h) */
#define WIDGET_VAR     4
#define WIDGET_IMAGE   11
#define WIDGET_ENTRY   14
#define WIDGET_SLIDER  17
#define WIDGET_BUTTON  18
#define WIDGET_CHECKBOX 19
#define WIDGET_COMBOBOX 21
#define WIDGET_PROGRESSBAR 22
#define WIDGET_NOTEBOOK 8
#define WIDGET_STATUSBAR 28

/* Map parent widget type to its primary update property.
   Used when a Var child binds to the parent's "main" property. */
static int32_t default_bind_prop(int32_t wtype) {
	switch (wtype) {
	case WIDGET_COMBOBOX:   return PROP_OPTIONS;
	case WIDGET_SLIDER:
	case WIDGET_PROGRESSBAR: return PROP_VALUE;
	case WIDGET_CHECKBOX:   return PROP_CHECKED;
	case WIDGET_IMAGE:      return PROP_URI;
	case WIDGET_NOTEBOOK:   return PROP_SELECTED;
	default:                return PROP_TEXT;
	}
}

#define FACE_MAX_NODES 512
#define FACE_MAX_PROPS_PER_NODE 32

typedef struct {
	int32_t  widget_type;
	uint32_t node_id;
	uint32_t parent_id;
	uint32_t session_id;
	uint32_t surface_id;

	int32_t  prop_keys[FACE_MAX_PROPS_PER_NODE];
	uint8_t  prop_types[FACE_MAX_PROPS_PER_NODE];
	const void *prop_vals[FACE_MAX_PROPS_PER_NODE];
	uint16_t prop_val_lens[FACE_MAX_PROPS_PER_NODE];
	/* Per-node scalar slots: prop_vals must stay valid until stage-1
	 * callbacks fire. A shared static buffer made every INT/FLOAT/BOOL
	 * prop read back the last value parsed (hello: width=margin(8)). */
	union { int64_t i; double f; uint8_t b; } prop_scalars[FACE_MAX_PROPS_PER_NODE];
	/* Var-binding default payload. Bind props do not use prop_scalars
	 * for the main value (prop_vals holds the var name), so numbers land
	 * there; strings point into the tree buffer (valid through stage-1). */
	uint8_t  prop_def_tag[FACE_MAX_PROPS_PER_NODE];
	const void *prop_def_vals[FACE_MAX_PROPS_PER_NODE];
	uint16_t prop_def_lens[FACE_MAX_PROPS_PER_NODE];
	uint8_t  prop_count;

	uint32_t child_ids[64];
	uint8_t  child_count;
} staged_node_t;

typedef struct {
	staged_node_t nodes[FACE_MAX_NODES];
	uint32_t      node_count;
	uint32_t      session_id;
	uint32_t      surface_id;
} staged_tree_t;

/* OPS logging helpers */
static const char *ops_tag_name(int8_t tag) {
	switch (tag) {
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

static void log_ops_parse_node(uint32_t idx, int32_t opcode, uint32_t depth,
                                uint32_t off, uint32_t children, uint32_t props) {
	log_ops("Parse [%u] widget=%d depth=%u off=%u children=%u props=%u",
	        idx, opcode, depth, off, children, props);
}

static void log_ops_parse_prop(int32_t key, int type, const char *val) {
	log_ops("Parse   prop key=%d %s%s%s", key, ops_tag_name(type),
	        val ? "='" : "", val ? val : "");
}

static void log_ops_parse_child(uint32_t parent_idx, int32_t parent_op,
                                 uint32_t child_num, uint32_t child_idx) {
	log_ops("Parse [%u] widget=%d child[%u]=%u", parent_idx, parent_op, child_num, child_idx);
}

static void log_ops_parse_done(uint32_t idx, int32_t opcode, uint32_t children, uint32_t props) {
	log_ops("Parse [%u] widget=%d done children=%u props=%u", idx, opcode, children, props);
}

/* --- Read helpers --- */

static int32_t read_i32(const uint8_t *p) {
	return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static int64_t read_i64(const uint8_t *p) {
	uint64_t v = 0;
	for (int i = 0; i < 8; i++)
		v |= ((uint64_t)p[i] << (i * 8));
	return (int64_t)v;
}

static double read_f64(const uint8_t *p) {
	int64_t raw = read_i64(p);
	double d;
	memcpy(&d, &raw, 8);
	return d;
}

/* --- Parse into staged tree --- */

static int parse_node(staged_tree_t *tree, const uint8_t *data,
                      uint32_t data_len, uint32_t *offset,
                      uint32_t depth, uint32_t parent_id) {
	if (depth > 64 || *offset + 4 > data_len) return -1;
	if (tree->node_count >= FACE_MAX_NODES) return -1;

	int32_t wopcode = read_i32(data + *offset);
	*offset += 4;

	log_debug("parse_node: offset=%u wopcode=%d depth=%u", *offset - 4, wopcode, depth);

	if (wopcode == 0) return 0;

	staged_node_t *node = &tree->nodes[tree->node_count];
	memset(node, 0, sizeof(*node));
	node->widget_type = wopcode;
	node->node_id = tree->node_count;
	node->parent_id = parent_id;
	node->surface_id = tree->surface_id;
	uint32_t my_idx = tree->node_count;
	tree->node_count++;

	log_ops_parse_node(my_idx, wopcode, depth, *offset - 4, 0, 0);

	/* Parse properties */
	while (*offset < data_len) {
		if (*offset + 4 > data_len) return -1;
		int32_t popcode = read_i32(data + *offset);
		if (popcode == 0) break;
		if (popcode > 0) break; /* child widget */
		*offset += 4;

		if (*offset >= data_len) return -1;
		int8_t tag = (int8_t)data[*offset];
		*offset += 1;

		if (node->prop_count >= FACE_MAX_PROPS_PER_NODE) {
			/* skip value */
			switch (tag) {
			case TAG_STRING:
				while (*offset < data_len && data[*offset] != '\0') (*offset)++;
				if (*offset < data_len) (*offset)++;
				break;
			case TAG_INT: case TAG_FLOAT:
				*offset += 8;
				break;
			case TAG_BOOL:
				*offset += 1;
				break;
			default:
				break;
			}
			continue;
		}

		uint8_t pi = node->prop_count;
		node->prop_keys[pi] = -popcode;
		node->prop_types[pi] = (uint8_t)tag;

		char val_buf[64] = {0};

		switch (tag) {
		case TAG_STRING:
			if (*offset >= data_len) return -1;
			node->prop_vals[pi] = data + *offset;
			{
				uint16_t slen = 0;
				while (*offset < data_len && data[*offset] != '\0') { (*offset)++; slen++; }
				if (*offset >= data_len) return -1;
				(*offset)++;
				node->prop_val_lens[pi] = slen;
				snprintf(val_buf, sizeof(val_buf), "'%.*s'", slen, (const char *)node->prop_vals[pi]);
			}
			break;
		case TAG_INT:
			if (*offset + 8 > data_len) return -1;
			{
				node->prop_scalars[pi].i = read_i64(data + *offset);
				node->prop_vals[pi] = &node->prop_scalars[pi].i;
				node->prop_val_lens[pi] = 8;
				snprintf(val_buf, sizeof(val_buf), "%lld", (long long)node->prop_scalars[pi].i);
			}
			*offset += 8;
			break;
		case TAG_FLOAT:
			if (*offset + 8 > data_len) return -1;
			{
				node->prop_scalars[pi].f = read_f64(data + *offset);
				node->prop_vals[pi] = &node->prop_scalars[pi].f;
				node->prop_val_lens[pi] = 8;
				snprintf(val_buf, sizeof(val_buf), "%f", node->prop_scalars[pi].f);
			}
			*offset += 8;
			break;
		case TAG_BOOL:
			if (*offset >= data_len) return -1;
			{
				node->prop_scalars[pi].b = data[*offset];
				node->prop_vals[pi] = &node->prop_scalars[pi].b;
				node->prop_val_lens[pi] = 1;
				snprintf(val_buf, sizeof(val_buf), "%d", node->prop_scalars[pi].b);
			}
			(*offset)++;
			break;
		case TAG_BIND_STRING: case TAG_BIND_INT:
		case TAG_BIND_FLOAT: case TAG_BIND_BOOL: {
			/* Binding — var name + optional default. Default is stored
			 * (not skipped): faces paint it and the app value-space
			 * seeds from it. See facade/doc/todo/defaults.md. */
			if (*offset >= data_len) return -1;
			uint32_t name_start = *offset;
			while (*offset < data_len && data[*offset] != '\0') (*offset)++;
			uint16_t name_len = *offset - name_start;
			if (*offset >= data_len) return -1;
			(*offset)++; /* skip null */
			snprintf(val_buf, sizeof(val_buf), "var='%.*s'", name_len, (const char *)(data + name_start));
			node->prop_def_tag[pi] = 0;
			node->prop_def_vals[pi] = NULL;
			node->prop_def_lens[pi] = 0;
			if (*offset < data_len) {
				int8_t def_tag = (int8_t)data[*offset];
				(*offset)++;
				if (def_tag != 0) {
					node->prop_def_tag[pi] = (uint8_t)def_tag;
					switch (def_tag) {
					case TAG_STRING: {
						uint32_t ds = *offset;
						while (*offset < data_len && data[*offset] != '\0') (*offset)++;
						node->prop_def_vals[pi] = data + ds;
						node->prop_def_lens[pi] = (uint16_t)(*offset - ds);
						if (*offset < data_len) (*offset)++;
						break;
					}
					case TAG_INT:
						if (*offset + 8 > data_len) return -1;
						node->prop_scalars[pi].i = read_i64(data + *offset);
						node->prop_def_vals[pi] = &node->prop_scalars[pi].i;
						node->prop_def_lens[pi] = 8;
						*offset += 8;
						break;
					case TAG_FLOAT:
						if (*offset + 8 > data_len) return -1;
						node->prop_scalars[pi].f = read_f64(data + *offset);
						node->prop_def_vals[pi] = &node->prop_scalars[pi].f;
						node->prop_def_lens[pi] = 8;
						*offset += 8;
						break;
					case TAG_BOOL:
						if (*offset >= data_len) return -1;
						node->prop_scalars[pi].b = data[*offset];
						node->prop_def_vals[pi] = &node->prop_scalars[pi].b;
						node->prop_def_lens[pi] = 1;
						(*offset)++;
						break;
					default:
						break;
					}
				}
			}
			/* Mark prop as binding type */
			node->prop_types[pi] = (uint8_t)tag;
			node->prop_vals[pi] = (void *)(data + name_start);
			node->prop_val_lens[pi] = name_len;
			break;
		}
		default:
			break;
		}

		log_ops_parse_prop(-popcode, tag, val_buf[0] ? val_buf : NULL);
		node->prop_count++;
	}

	/* Parse children */
	while (*offset + 4 <= data_len) {
		int32_t peek = read_i32(data + *offset);
		if (peek == 0) { *offset += 4; break; }
		if (peek <= 0) break;
		if (node->child_count >= 64) break;

		uint32_t child_start = tree->node_count;
		log_ops_parse_child(my_idx, wopcode, node->child_count, child_start);
		if (parse_node(tree, data, data_len, offset, depth + 1, my_idx) < 0)
			return -1;
		node->child_ids[node->child_count++] = child_start;
	}

	log_ops_parse_done(my_idx, wopcode, node->child_count, node->prop_count);

	return 0;
}

/* --- Public: parse tree and fire callbacks --- */

int face_parse_tree(facade_face_conn_t *f, uint32_t session_id, uint32_t surface_id,
                    const uint8_t *data, uint32_t len) {
	if (!f || !data || len < 4) return FACADE_FACE_ERR_TREE;

	/* C3: stage buffer is per-call, not process-global — two face_conn_t
	 * in one process must not share parse state (was static g_staged). */
	staged_tree_t *staged = calloc(1, sizeof(*staged));
	if (!staged) return FACADE_FACE_ERR_NOMEM;

	staged->session_id = session_id;
	staged->surface_id = surface_id;

	log_ops("Parse start s%u/%u len=%u", session_id, surface_id, len);

	uint32_t offset = 0;
	if (parse_node(staged, data, len, &offset, 0, UINT32_MAX) < 0) {
		log_error("face: tree parse failed at offset=%u len=%u", offset, len);
		free(staged);
		return FACADE_FACE_ERR_TREE;
	}

	log_debug("Parse done nodes=%u", staged->node_count);

	/* Replace this surface's bindings for the new tree (session-scoped
	 * registry — other surfaces in the session keep theirs). */
	face_bind_clear_surface(f, session_id, surface_id);
	face_bind_session_t *bs = face_bind_session_ensure(f, session_id);

	/* Stage 1: fire on_widget + on_prop + on_bind per node */
	for (uint32_t i = 0; i < staged->node_count; i++) {
		staged_node_t *node = &staged->nodes[i];

		if (f->on_widget)
			f->on_widget(session_id, surface_id, node->widget_type, node->node_id,
			             node->child_count, node->child_ids, f->widget_ud);

		for (uint8_t p = 0; p < node->prop_count; p++) {
			int32_t key = node->prop_keys[p];
			int8_t type = (int8_t)node->prop_types[p];

			/* Bindings go to on_bind */
			if (type == TAG_BIND_STRING || type == TAG_BIND_INT ||
			    type == TAG_BIND_FLOAT || type == TAG_BIND_BOOL) {
				/* Extract var name from the raw data pointer */
				/* For bindings, prop_vals points to the var name string */
				const char *var_name = (const char *)node->prop_vals[p];

				/* Var is non-rendering — bind to the parent widget instead */
				uint32_t bind_node_id = node->node_id;
				int32_t  bind_prop_key = key;
				if (node->widget_type == WIDGET_VAR &&
				    node->parent_id < staged->node_count) {
					staged_node_t *parent = &staged->nodes[node->parent_id];
					bind_node_id = parent->node_id;
					bind_prop_key = default_bind_prop(parent->widget_type);
				}

				if (bs && bs->binding_count < FACE_MAX_BINDINGS) {
					uint32_t bi = bs->binding_count;
					struct face_binding *b = &bs->bindings[bi];
					strncpy(b->var_name, var_name, 63);
					b->var_name[63] = '\0';
					b->session_id = session_id;
					b->surface_id = surface_id;
					b->node_id = bind_node_id;
					b->prop_key = bind_prop_key;
					b->val_type = (uint8_t)(type < 0 ? -type : type);
					b->has_default = 0;
					if (node->prop_def_tag[p]) {
						b->has_default = 1;
						if (node->prop_def_tag[p] == TAG_STRING) {
							uint16_t n = node->prop_def_lens[p];
							if (n > 63) n = 63;
							if (node->prop_def_vals[p])
								memcpy(b->default_str, node->prop_def_vals[p], n);
							b->default_str[n] = '\0';
						} else if (node->prop_def_tag[p] == TAG_BOOL) {
							b->default_val.b = *(const uint8_t *)node->prop_def_vals[p];
						} else if (node->prop_def_tag[p] == TAG_INT) {
							b->default_val.i = *(const int64_t *)node->prop_def_vals[p];
						} else if (node->prop_def_tag[p] == TAG_FLOAT) {
							b->default_val.f = *(const double *)node->prop_def_vals[p];
						}
					}
					bs->binding_count++;
					uint32_t h = var_hash_fn(b->var_name);
					bs->var_hash_next[bi] = bs->var_hash_head[h];
					bs->var_hash_head[h] = bi;
					log_ops("BIND: var='%s' s%u/%u node=%u prop=%d",
					        var_name, session_id, surface_id,
					        bind_node_id, bind_prop_key);
				}

				if (f->on_bind)
					f->on_bind(session_id, surface_id, bind_node_id, bind_prop_key, type,
					           var_name, f->bind_ud);
				continue;
			}

			if (f->on_prop)
				f->on_prop(session_id, surface_id, node->node_id, key, type,
				           node->prop_vals[p], node->prop_val_lens[p], f->prop_ud);
		}
	}

	free(staged);
	/* Paint live ?? default now that every widget/binding exists.
	 * on_done is NOT fired here — dispatch_surface calls face_parse_tree
	 * then on_config then on_done. Firing on_done here double-invoked it
	 * (two FACE_READY sends). */
	face_apply_initial_values(f, session_id, surface_id);
	return 0;
}
