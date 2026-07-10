/* validate.c */
/* Pass 2: Semantic validation against widget/property schema */

#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* Widget opcodes (from generated opcodes.h) */
#ifndef WIDGET_ERROR
#define WIDGET_ERROR 1
#endif
#ifndef WIDGET_GRID
#define WIDGET_GRID 29
#endif
#ifndef WIDGET_FILEPICKER
#define WIDGET_FILEPICKER 30
#endif

/* Schema: allowed properties per widget (opcode -> list of property opcodes) */

typedef struct {
	int32_t props[32];
	uint8_t count;
} WidgetSchema;

static const WidgetSchema schema[] = {
	[WIDGET_ERROR - WIDGET_ERROR]       = { {2, 3}, 2 },                         /* text, alt_text */
	[2 - WIDGET_ERROR]                  = { {1}, 1 },                            /* App: name */
	[3 - WIDGET_ERROR]                  = { {5, 4, 6, 7, 8, 3}, 6 },            /* Window */
	[4 - WIDGET_ERROR]                  = { {9, 10}, 2 },                        /* Var: bind, default */
	[5 - WIDGET_ERROR]                  = { {11, 4, 12, 42, 13, 3}, 6 },        /* Box */
	[6 - WIDGET_ERROR]                  = { {2, 12, 14, 15, 13, 3}, 6 },        /* Label */
	[7 - WIDGET_ERROR]                  = { {37, 38, 13, 3}, 4 },               /* ScrolledViewport */
	[8 - WIDGET_ERROR]                  = { {40, 15, 13, 3}, 4 },               /* Notebook */
	[9 - WIDGET_ERROR]                  = { {6, 39, 13}, 3 },                   /* HSpacer */
	[10 - WIDGET_ERROR]                 = { {7, 39, 13}, 3 },                   /* VSpacer */
	[11 - WIDGET_ERROR]                 = { {34, 35, 36, 3, 16, 13}, 6 },       /* Image */
	[12 - WIDGET_ERROR]                 = { {11, 13, 3}, 3 },                   /* Separator */
	[13 - WIDGET_ERROR]                 = { {2, 21}, 2 },                       /* Link */
	[14 - WIDGET_ERROR]                 = { {1, 2, 17, 18, 19, 20, 15, 13, 3}, 9 },/* Entry */
	[15 - WIDGET_ERROR]                 = { {2, 17, 12, 14, 20, 15, 13, 3}, 8 },/* TextArea */
	[16 - WIDGET_ERROR]                 = { {23, 6, 7, 45, 19, 15, 13, 3}, 8 }, /* Stepper */
	[17 - WIDGET_ERROR]                 = { {23, 11, 15, 13, 3}, 5 },           /* Slider */
	[18 - WIDGET_ERROR]                 = { {2, 16, 15, 13, 3}, 5 },            /* Button */
	[19 - WIDGET_ERROR]                 = { {2, 22, 12, 20, 15, 13, 3}, 7 },    /* Checkbox */
	[20 - WIDGET_ERROR]                 = { {2, 23, 22, 12, 20, 15, 13, 3}, 8 },/* Radio */
	[21 - WIDGET_ERROR]                 = { {1, 24, 41, 12, 20, 15, 13, 3}, 8 },/* ComboBox */
	[22 - WIDGET_ERROR]                 = { {23, 11, 2, 15, 13, 3}, 6 },        /* ProgressBar */
	[23 - WIDGET_ERROR]                 = { {13, 3}, 2 },                       /* MenuBar */
	[24 - WIDGET_ERROR]                 = { {2, 13, 3}, 3 },                    /* Menu */
	[25 - WIDGET_ERROR]                 = { {2, 33, 27, 22, 13, 3}, 6 },        /* MenuItem */
	[26 - WIDGET_ERROR]                 = { {13, 3}, 2 },                       /* Toolbar */
	[27 - WIDGET_ERROR]                 = { {2, 33, 27, 13, 3}, 5 },            /* ToolItem */
	[28 - WIDGET_ERROR]                 = { {1, 2, 16, 28, 15, 13, 3}, 7 },    /* StatusBar */
	[29 - WIDGET_ERROR]                 = { {25, 26, 13, 3}, 4 },               /* Grid */
	[30 - WIDGET_ERROR]                 = { {1, 2, 4, 36, 46, 20, 15, 13, 3}, 9 }, /* FilePicker */
};

#define SCHEMA_COUNT (sizeof(schema) / sizeof(schema[0]))

static int prop_allowed(int32_t widget_opcode, int32_t prop_opcode) {
	if (widget_opcode < 0) return 1;
	if (widget_opcode < WIDGET_ERROR || widget_opcode > WIDGET_GRID) return 0;
	int idx = widget_opcode - WIDGET_ERROR;
	if (idx < 0 || idx >= (int)SCHEMA_COUNT) return 0;
	const WidgetSchema *s = &schema[idx];
	for (uint8_t i = 0; i < s->count; i++) {
		if (s->props[i] == prop_opcode) return 1;
	}
	return 0;
}

MasqueErrorList masque_validate(const MasqueTree *tree) {
	MasqueErrorList result = {NULL, 0};
	if (!tree) return result;

	uint32_t err_cap = 16;
	result.errors = malloc(err_cap * sizeof(MasqueError));
	if (!result.errors) return result;

	for (uint32_t i = 0; i < tree->prop_count; i++) {
		const MasqueProperty *prop = &tree->props[i];
		const MasqueNode *node = &tree->nodes[prop->node_idx];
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
