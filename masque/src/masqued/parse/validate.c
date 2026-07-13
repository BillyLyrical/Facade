/* validate.c */
/* Pass 2: Semantic validation against widget/property schema */
/*
 * The allowed-properties schema is GENERATED from spec files.
 * Do not edit the schema here — edit the .spec files in:
 *   spec/Widgets.d/W*.spec        (widget definitions + allowed properties)
 *   spec/properties.d/P*.spec     (property definitions)
 * Then regenerate:
 *   cd masque && perl tools/make_validate.pl
 *
 * This file contains only the validation logic. The schema data lives
 * in allowed_props.h (generated bitmap of allowed properties per widget).
 */

#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

#include "opcodes.h"
#include "allowed_props.h"

MasqueErrorList masque_validate(const MasqueTree *tree) {
	MasqueErrorList result = {NULL, 0};
	if (!tree) return result;

	uint32_t err_cap = 16;
	result.errors = malloc(err_cap * sizeof(MasqueError));
	if (!result.errors) return result;

	for (uint32_t i = 0; i < tree->prop_count; i++) {
		const MasqueProperty *prop = &tree->props[i];
		const MasqueNode *node = &tree->nodes[prop->node_idx];
		/* Skip meta widgets (negative opcodes), WIDGET_END, and removed properties (opcode 0) */
		if (node->opcode <= 0) continue;
		if (prop->opcode == 0) continue;
		if (!prop_allowed(node->opcode, prop->opcode)) {
			if (result.count >= err_cap) {
				err_cap *= 2;
				MasqueError *tmp = realloc(result.errors, err_cap * sizeof(MasqueError));
				if (!tmp) break;
				result.errors = tmp;
			}
			result.errors[result.count].line = prop->line;
			result.errors[result.count].col = prop->col;
			result.errors[result.count].msg = "property not allowed for this widget";
			log_debug("validation: property %d not allowed on widget %d at %d:%d",
			          prop->opcode, node->opcode, prop->line, prop->col);
			result.count++;
		}
	}

	if (result.count == 0) {
		free(result.errors);
		result.errors = NULL;
	}
	return result;
}

void masque_error_free(MasqueErrorList errors) {
	free(errors.errors);
}
