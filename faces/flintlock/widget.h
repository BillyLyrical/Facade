/* widget.h */
#ifndef FLINTLOCK_WIDGET_H
#define FLINTLOCK_WIDGET_H

#include "flintlock.h"

void widget_build_tree(FlintlockCtx *ctx);

/* Destroy all FLTK windows for a surface and clear widget fl pointers. */
void flintlock_destroy_windows(FlintlockSurface *surf);

/* Suppress onchange while repopulating a live Fl_Choice (user_data is FlintlockCb*). */
void flintlock_choice_suppress(void *fl_widget, int on);

#endif
