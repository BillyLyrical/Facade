/* macro_registry.c */
/* Registry of macro definitions. */
/* Lookup priority: file-scoped → DB → not found. */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Public API --- */

MacroRegistry *macro_registry_new(void) {
	MacroRegistry *reg = calloc(1, sizeof(MacroRegistry));
	return reg;
}

void macro_registry_free(MacroRegistry *reg) {
	if (!reg) return;
	for (uint32_t i = 0; i < reg->count; i++) {
		for (uint32_t j = 0; j < reg->defs[i].param_count; j++)
			free(reg->defs[i].param_names[j]);
		free(reg->defs[i].ast_data);
	}
	free(reg->defs);
	free(reg);
}

/* Register a macro from a parsed Macro[...] block.
 * The AST is serialized and stored. Returns 0 on success, -1 on error. */
int macro_registry_add(MacroRegistry *reg, const char *name,
                       const char **param_names, uint32_t param_count,
                       const MasqueTree *ast) {
	if (!reg || !name || param_count > 16) return -1;

	/* Grow if needed */
	if (reg->count >= reg->cap) {
		uint32_t cap = reg->cap ? reg->cap * 2 : 16;
		MacroDef *tmp = realloc(reg->defs, cap * sizeof(MacroDef));
		if (!tmp) return -1;
		reg->defs = tmp;
		reg->cap = cap;
	}

	MacroDef *def = &reg->defs[reg->count];
	memset(def, 0, sizeof(MacroDef));

	/* Name */
	strncpy(def->name, name, sizeof(def->name) - 1);

	/* Params */
	def->param_count = param_count;
	for (uint32_t i = 0; i < param_count; i++) {
		def->param_names[i] = strdup(param_names[i]);
		if (!def->param_names[i]) {
			/* Cleanup partial */
			for (uint32_t j = 0; j < i; j++) free(def->param_names[j]);
			return -1;
		}
	}

	/* Serialize AST */
	if (ast) {
		def->ast_data = macro_serialize(ast, &def->ast_size);
		if (!def->ast_data && ast->node_count > 0) {
			for (uint32_t j = 0; j < param_count; j++)
				free(def->param_names[j]);
			return -1;
		}
	}

	reg->count++;
	log_debug("macro_registry: added '%s' with %u params", name, param_count);
	return 0;
}

/* Look up a macro by name. Returns NULL if not found. */
const MacroDef *macro_registry_lookup(const MacroRegistry *reg, const char *name) {
	if (!reg || !name) return NULL;
	for (uint32_t i = 0; i < reg->count; i++) {
		if (strcmp(reg->defs[i].name, name) == 0)
			return &reg->defs[i];
	}
	return NULL;
}
