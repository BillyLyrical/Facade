#ifndef FACADE_LIFECYCLE_REPLACE_H
#define FACADE_LIFECYCLE_REPLACE_H

/*
 * REPLACING cutover (Phase 5): hot-reload and face-swap.
 *
 * RUNNING --REPLACE--> REPLACING --FACE_READY--> RUNNING
 *
 * begin: hide old viewer surface (CMD_HIDE_SURFACE), then build/send the
 *        tree on the target face (same face for reload, new face for swap).
 * finish: OK_SURFACE(reason) to the app; destroy old face surface if the
 *         face changed.
 */

#include "../facaded.h"

/* REPLACE entry action. Uses surf->replace_reason and surf->switch_face_type
 * (NULL = same face reload). */
void lifecycle_effects_begin_replace(facade_surface_t *surf);

/* FACE_READY while REPLACING: complete cutover. */
void lifecycle_effects_finish_replace(facade_surface_t *surf);

#endif
