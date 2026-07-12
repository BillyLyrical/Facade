#ifndef LINT_H
#define LINT_H

#include "parser.h"

/* Lint warnings — reuse MasqueErrorList from validate */
MasqueErrorList masque_lint(const MasqueTree *tree, const char *source);

#endif
