#ifndef LINT_H
#define LINT_H

#include "parser.h"

/* Lint warnings — reuse FacadeErrorList from validate */
FacadeErrorList facade_lint(const FacadeTree *tree, const char *source);

#endif
