#ifndef VENEER_WIDGET_H
#define VENEER_WIDGET_H

#include "veneer.h"

void widget_build_tree(VeneerCtx *ctx);

/* Re-render muted styling after a live Var push — see widget.c for why
 * this rebuilds the whole label attr list. */
void widget_apply_muted(VeneerWidget *w, GtkWidget *gtk);

#endif
