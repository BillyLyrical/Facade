#ifndef FACADE_LIFECYCLE_SURFACE_SM_H
#define FACADE_LIFECYCLE_SURFACE_SM_H

/* Per-surface lifecycle SM (facaded). Table + handlers live in surface_sm.c.
 * Handlers own effects (IPC, timers, free). Callers only pick the event
 * and sm_run — never sm_set_state, never send/free around the table. */

#include "../facaded.h"

extern const sm_transition_t surface_sm_table[8][SURFACE_EV_COUNT];
extern const char *surface_state_names[];
extern const char *surface_event_names[];

#endif
