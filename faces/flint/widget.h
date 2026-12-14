/* widget.h */
#ifndef FLINT_WIDGET_H
#define FLINT_WIDGET_H

#include "flint.h"

void widget_build_tree(FlintCtx *ctx);

/* Destroy all FLTK windows for a surface and clear widget fl pointers. */
void flint_destroy_windows(FlintSurface *surf);

/* Suppress onchange while repopulating a live Fl_Choice (user_data is FlintCb*). */
void flint_choice_suppress(void *fl_widget, int on);

#endif
