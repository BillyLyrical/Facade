/* face_swap.c */
/* Face swap: start REPLACING on each surface (Phase 5 cutover in replace.c). */

#include "session.h"
#include "../lifecycle/replace.h"
#include "../internal.h"
#include "../spawn.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

int session_switch_face(facaded_t *m, const char *new_face_type) {
	if (!m || !new_face_type) return -1;

	int swapped = 0;

	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (sm_state(&surf->sm) != SURFACE_RUNNING) continue;
			if (!surf->face_type) continue;
			if (strcmp(surf->face_type, new_face_type) == 0) continue;

			log_info("SWITCH: session %u surface %u app='%s' from '%s' to '%s'",
			         s->id, surf->id, s->app_name, surf->face_type, new_face_type);

			surf->replace_reason = REASON_FACE_SWAP;
			free(surf->switch_face_type);
			surf->switch_face_type = strdup(new_face_type);
			sm_run(&surf->sm, SURFACE_EV_REPLACE);
			swapped++;
		}
	}

	log_info("SWITCH: %d surfaces switching to '%s'", swapped, new_face_type);
	return swapped > 0 ? 0 : -1;
}
