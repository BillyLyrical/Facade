#ifndef LINT_H
#define LINT_H

#include "parser.h"

/* Lint warnings — reuse FacadeErrorList from validate.
 * Dense blueprints are fine: there is no many-children rule. */
FacadeErrorList facade_lint(const FacadeTree *tree, const char *source);

/* Blueprint density stats (informational; never a lint failure). */
typedef struct {
	uint32_t widgets;          /* runtime widget nodes (opcode > 0) */
	uint32_t props;
	uint32_t windows;          /* Window + Dialog */
	uint32_t max_depth;
	uint32_t busiest_children; /* max direct children among runtime nodes */
	int32_t  busiest_opcode;
	int      busiest_line;
	int      busiest_col;
} FacadeBlueprintStats;

void facade_blueprint_stats(const FacadeTree *tree, FacadeBlueprintStats *out);

#endif
