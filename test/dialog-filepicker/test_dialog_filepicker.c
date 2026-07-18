/* test_dialog_filepicker.c */
/* Test Dialog and FilePicker parse + validation */

#define FACADE_LOG_FILE
#include "../../facade/src/log.h"

#include "../../facade/src/facaded/parse/parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *read_file(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) { fclose(f); return NULL; }
	char *buf = malloc(len + 1);
	if (!buf) { fclose(f); return NULL; }
	size_t n = fread(buf, 1, len, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static const char *widget_name(int32_t type) {
	switch (type) {
	case 2:  return "App";
	case 3:  return "Window";
	case 5:  return "Box";
	case 6:  return "Label";
	case 12: return "Separator";
	case 14: return "Entry";
	case 18: return "Button";
	case 30: return "FilePicker";
	case 31: return "Dialog";
	default: return "?";
	}
}

int main(int argc, char **argv) {
	const char *bp_path = argc > 1 ? argv[1] :
		"tests/dialog-filepicker/test_dialog_filepicker.blueprint";

	char log_path[256];
	snprintf(log_path, sizeof(log_path), "%s/dev/tmp/test_dialog_fp.log", getenv("HOME"));
	log_init(log_path);

	const char *text = read_file(bp_path);
	if (!text) {
		fprintf(stderr, "FAIL: cannot read %s\n", bp_path);
		return 1;
	}

	printf("=== Parsing blueprint (%zu bytes) ===\n", strlen(text));

	const char *err_msg = NULL;
	int err_line = 0, err_col = 0;
	FacadeTree *tree = facade_parse(text, NULL, &err_msg, &err_line, &err_col);
	free((void *)text);

	if (!tree) {
		printf("PARSE ERROR at line %d col %d: %s\n",
		       err_line, err_col, err_msg ? err_msg : "unknown");
		log_close();
		return 1;
	}
	printf("Parse: PASS (%u nodes, %u props)\n", tree->node_count, tree->prop_count);

	printf("=== Validating ===\n");
	FacadeErrorList verrs = facade_validate(tree);
	if (verrs.count > 0) {
		printf("VALIDATION ERRORS (%u):\n", verrs.count);
		for (uint32_t i = 0; i < verrs.count; i++) {
			printf("  line %d col %d: %s\n",
			       verrs.errors[i].line, verrs.errors[i].col,
			       verrs.errors[i].msg);
		}
		facade_error_free(verrs);
		facade_tree_free(tree);
		log_close();
		return 1;
	}
	printf("Validate: PASS (0 errors)\n");

	printf("=== Emitter output ===\n");
	FacadeStream stream = facade_emit(tree);
	printf("emitted %u bytes\n", stream.size);
	for (uint32_t i = 0; i < stream.size; i++) {
		if (i % 16 == 0) printf("\n  %04x: ", i);
		printf("%02x ", stream.bytes[i]);
	}
	printf("\n\n");

	printf("=== Widget tree ===\n");
	for (uint32_t i = 0; i < tree->node_count; i++) {
		const FacadeNode *n = &tree->nodes[i];
		const char *name = widget_name(n->opcode);
		printf("  [%u] %s opcode=%d children=%u props=%u\n",
		       i, name, n->opcode, n->child_count, n->prop_count);
	}

	printf("=== Children array ===\n");
	for (uint32_t i = 0; i < tree->node_count; i++) {
		const FacadeNode *n = &tree->nodes[i];
		if (n->child_count > 0) {
			printf("  node[%u] %s child_start=%u children:", i, widget_name(n->opcode), n->child_start);
			for (uint32_t j = 0; j < n->child_count; j++) {
				printf(" %u(%s)", tree->children[n->child_start + j],
				       widget_name(tree->nodes[tree->children[n->child_start + j]].opcode));
			}
			printf("\n");
		}
	}

	facade_tree_free(tree);
	facade_stream_free(stream);
	log_close();
	printf("=== ALL PASS ===\n");
	return 0;
}
