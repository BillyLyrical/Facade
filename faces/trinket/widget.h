/* widget.h — trinket widget dispatch (veneer mirror, no GLib) */

#ifndef TRINKET_WIDGET_H
#define TRINKET_WIDGET_H

#include "trinket.h"

/* Emit the muted/unmuted configure for a widget — see widget.c.
 * Shared by the build handler and live on_var so the look cannot drift. */
void trinket_emit_muted(TrinkWidget *w, const char *path, int muted, TrinkSb *sb);

#endif
