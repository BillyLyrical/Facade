#ifndef PEWTER_WIDGET_H
#define PEWTER_WIDGET_H

#include "pewter.h"

void widget_set_active_surface(PewSurface *s);
PewSurface *widget_active_surface(void);
void widget_activate(newtComponent co);
PewWidget *pew_widget_for_co(PewTree *tree, newtComponent co);

#endif
