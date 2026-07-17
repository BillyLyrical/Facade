/* test_blueprint.c */
/* Test parser → emitter → face_tree round-trip without GUI */

#define MASQUE_LOG_FILE
#include "../../masque/src/log.h"

#include "../../masque/src/masqued/parse/parser.h"
#include "../../masque/src/com/wire.h"
#include "../../masque/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *widget_name(int32_t type) {
	switch (type) {
	case 2:  return "App";
	case 3:  return "Window";
	case 5:  return "Box";
	case 6:  return "Label";
	case 7:  return "ScrolledViewport";
	case 12: return "Separator";
	case 13: return "Link";
	case 14: return "Entry";
	case 18: return "Button";
	case 19: return "Checkbox";
	case 23: return "MenuBar";
	case 25: return "MenuItem";
	case 26: return "Toolbar";
	case 28: return "StatusBar";
	case 29: return "Grid";
	default: return "?";
	}
}

/* Minimal staged tree for face_tree round-trip simulation */
typedef struct {
	int32_t  widget_type;
	uint32_t node_id;
	uint32_t child_ids[64];
	uint8_t  child_count;
	int32_t  prop_keys[32];
	uint8_t  prop_types[32];
	const void *prop_vals[32];
	uint16_t prop_val_lens[32];
	uint8_t  prop_count;
} TestNode;

typedef struct {
	TestNode nodes[512];
	uint32_t count;
} TestTree;

static TestTree g_tree;

static int32_t read_i32(const uint8_t *p) {
	return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void parse_emitted(const uint8_t *data, uint32_t len) {
	uint32_t off = 0;
	g_tree.count = 0;

	while (off + 4 <= len) {
		int32_t opcode = read_i32(data + off);
		if (opcode == 0) { off += 4; break; }
		if (g_tree.count >= 512) break;

		TestNode *n = &g_tree.nodes[g_tree.count];
		memset(n, 0, sizeof(*n));
		n->widget_type = opcode;
		n->node_id = g_tree.count;
		g_tree.count++;
		off += 4;

		/* skip properties */
		while (off < len) {
			int32_t pop = read_i32(data + off);
			if (pop == 0 || pop > 0) break;
			off += 4;
			if (off >= len) break;
			int8_t tag = (int8_t)data[off++];
			switch (tag) {
			case TAG_STRING:
				while (off < len && data[off] != '\0') off++;
				if (off < len) off++;
				break;
			case TAG_INT: case TAG_FLOAT:
				off += 8;
				break;
			case TAG_BOOL:
				off += 1;
				break;
			default:
				break;
			}
		}

		/* skip children (recurse past them) */
		while (off + 4 <= len) {
			int32_t peek = read_i32(data + off);
			if (peek == 0) { off += 4; break; }
			if (peek <= 0) break;
			/* it's a child — skip its subtree */
			off += 4;
			/* skip its props */
			while (off < len) {
				int32_t pp = read_i32(data + off);
				if (pp == 0 || pp > 0) break;
				off += 4;
				if (off >= len) break;
				int8_t t = (int8_t)data[off++];
				switch (t) {
				case TAG_STRING:
					while (off < len && data[off] != '\0') off++;
					if (off < len) off++;
					break;
				case TAG_INT: case TAG_FLOAT: off += 8; break;
				case TAG_BOOL: off += 1; break;
				default: break;
				}
			}
		}
	}
}

static int test_blueprint(const char *name, const char *source) {
	printf("\n=== %s ===\n", name);
	printf("Source: %s\n", source);

	const char *err = NULL;
	int line = 0, col = 0;
	MasqueTree *tree = masque_parse(source, NULL, &err, &line, &col);
	if (!tree) {
		printf("FAIL: parse error: %s at %d:%d\n", err ? err : "?", line, col);
		return 1;
	}
	printf("Parse OK: %u nodes, root=%u\n", tree->node_count, tree->root_idx);

	/* Validate */
	MasqueErrorList errors = masque_validate(tree);
	if (errors.count > 0) {
		printf("FAIL: %u validation errors, first: %s at %d:%d\n",
		       errors.count, errors.errors[0].msg,
		       errors.errors[0].line, errors.errors[0].col);
		masque_error_free(errors);
		masque_tree_free(tree);
		return 1;
	}
	masque_error_free(errors);
	printf("Validate OK\n");

	/* Emit */
	MasqueStream stream = masque_emit(tree);
	masque_tree_free(tree);

	if (!stream.bytes || stream.size == 0) {
		printf("FAIL: emit produced empty stream\n");
		return 1;
	}
	printf("Emit OK: %u bytes\n", stream.size);

	/* Parse emitted stream (simulates face_tree) */
	parse_emitted(stream.bytes, stream.size);
	masque_stream_free(stream);

	printf("Face-tree parse OK: %u nodes\n", g_tree.count);

	/* Verify structure */
	for (uint32_t i = 0; i < g_tree.count; i++) {
		TestNode *n = &g_tree.nodes[i];
		printf("  [%u] %s children=%d props=%d\n",
		       n->node_id, widget_name(n->widget_type),
		       n->child_count, n->prop_count);
	}

	printf("PASS\n");
	return 0;
}

int main(void) {
	log_init("/dev/null");
	int fails = 0;

	fails += test_blueprint("Minimal App",
		"App[ Window[ title(\"Test\") width(300) height(200) ] ]");

	fails += test_blueprint("Button with onclick",
		"App[ Window[ title(\"Btn\") width(400) height(300) "
		"Box[ orientation(\"vertical\") "
		"Label[ text(\"Hello\") ] "
		"Button[ text(\"OK\") onclick(\"ok\") ] "
		"Button[ text(\"Quit\") onclick(\"quit\") ] ] ] ]");

	fails += test_blueprint("Multiple widgets",
		"App[ Window[ title(\"Multi\") width(500) height(400) "
		"Box[ orientation(\"horizontal\") "
		"Label[ text(\"Left\") ] "
		"Separator[ orientation(\"vertical\") ] "
		"Label[ text(\"Right\") ] ] ] ]");

	fails += test_blueprint("Entry field",
		"App[ Window[ title(\"Form\") width(400) height(200) "
		"Box[ orientation(\"vertical\") "
		"Entry[ placeholder(\"Type here...\") ] "
		"Button[ text(\"Submit\") onclick(\"submit\") ] ] ] ]");

	fails += test_blueprint("Nested boxes",
		"App[ Window[ title(\"Nested\") width(600) height(400) "
		"Box[ orientation(\"vertical\") "
		"Box[ orientation(\"horizontal\") "
		"Label[ text(\"A\") ] "
		"Label[ text(\"B\") ] ] "
		"Box[ orientation(\"horizontal\") "
		"Label[ text(\"C\") ] "
		"Label[ text(\"D\") ] ] ] ] ]");

	printf("\n=== %d/%d tests passed ===\n", 5 - fails, 5);
	return fails ? 1 : 0;
}
