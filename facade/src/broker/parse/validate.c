/* validate.c */
/* Pass 2: Semantic validation against widget/property schema */
/*
 * The allowed-properties schema is GENERATED from spec files.
 * Do not edit the schema here — edit the .spec files in:
 *   spec/Widgets.d/W*.spec        (widget definitions + allowed properties)
 *   spec/properties.d/P*.spec     (property definitions)
 * Then regenerate:
 *   cd facade && perl tools/make_validate.pl
 *
 * This file contains only the validation logic. The schema data lives
 * in allowed_props.h (generated bitmap of allowed properties per widget).
 */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "../../log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "opcodes.h"
#include "allowed_props.h"
#include "reverse_opcodes.h"

FacadeErrorList facade_validate(const FacadeTree *tree) {
	FacadeErrorList result = {NULL, 0};
	if (!tree) return result;

	uint32_t err_cap = 16;
	result.errors = malloc(err_cap * sizeof(FacadeError));
	if (!result.errors) return result;

	for (uint32_t i = 0; i < tree->prop_count; i++) {
		const FacadeProperty *prop = &tree->props[i];
		const FacadeNode *node = &tree->nodes[prop->node_idx];
		/* Skip meta widgets (negative opcodes) and WIDGET_END */
		if (node->opcode <= 0) continue;
		/* Unknown property (opcode 0) — not a recognized property name */
		if (prop->opcode == 0) {
			if (result.count >= err_cap) {
				err_cap *= 2;
				FacadeError *tmp = realloc(result.errors, err_cap * sizeof(FacadeError));
				if (!tmp) break;
				result.errors = tmp;
			}
			result.errors[result.count].line = prop->line;
			result.errors[result.count].col = prop->col;
			/* C3: each msg owns its storage (was one shared static) */
			result.errors[result.count].msg = strdup("unknown property");
			log_debug("validation: unknown property on widget '%s' at %d:%d",
			          widget_name(node->opcode), prop->line, prop->col);
			result.count++;
			continue;
		}
		if (!prop_allowed(node->opcode, prop->opcode)) {
			if (result.count >= err_cap) {
				err_cap *= 2;
				FacadeError *tmp = realloc(result.errors, err_cap * sizeof(FacadeError));
				if (!tmp) break;
				result.errors = tmp;
			}
			char errmsg[256];
			snprintf(errmsg, sizeof(errmsg), "property '%s' not allowed on widget '%s'",
			         property_name(prop->opcode), widget_name(node->opcode));
			result.errors[result.count].line = prop->line;
			result.errors[result.count].col = prop->col;
			result.errors[result.count].msg = strdup(errmsg);
			log_debug("validation: %s at %d:%d", errmsg, prop->line, prop->col);
			result.count++;
		}
	}

	if (result.count == 0) {
		free(result.errors);
		result.errors = NULL;
	}
	return result;
}

void facade_error_free(FacadeErrorList errors) {
	if (!errors.errors) return;
	for (uint32_t i = 0; i < errors.count; i++)
		free((char *)errors.errors[i].msg);
	free(errors.errors);
}
