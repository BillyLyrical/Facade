/* face_swap.c */
/* Face swap: start REPLACING on each surface (Phase 5 cutover in replace.c).
 * app_filter selects target apps so commander can move countdown only —
 * empty/NULL keeps the old global behaviour. */

#include "session.h"
#include "../lifecycle/replace.h"
#include "../internal.h"
#include "../spawn.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

static int session_matches_filter(const facade_session_t *s, const char *filter) {
	if (!filter || !filter[0]) return 1;
	if (s->app_name && strcmp(s->app_name, filter) == 0) return 1;
	if (s->app_identity && strcmp(s->app_identity, filter) == 0) return 1;
	return 0;
}

int session_switch_face(facaded_t *m, const char *new_face_type,
                        const char *app_filter) {
	if (!m || !new_face_type) return -1;

	int swapped = 0;

	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		if (!session_matches_filter(s, app_filter)) continue;

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (sm_state(&surf->sm) != SURFACE_RUNNING) continue;
			if (!surf->face_type) continue;
			if (strcmp(surf->face_type, new_face_type) == 0) continue;

			log_info("SWITCH: session %u surface %u app='%s' id='%s' from '%s' to '%s'",
			         s->id, surf->id,
			         s->app_name ? s->app_name : "?",
			         s->app_identity ? s->app_identity : "?",
			         surf->face_type, new_face_type);

			surf->replace_reason = REASON_FACE_SWAP;
			free(surf->switch_face_type);
			surf->switch_face_type = strdup(new_face_type);
			sm_run(&surf->sm, SURFACE_EV_REPLACE);
			swapped++;
		}
	}

	log_info("SWITCH: %d surfaces → '%s' (filter='%s')",
	         swapped, new_face_type,
	         (app_filter && app_filter[0]) ? app_filter : "*");
	return swapped > 0 ? 0 : -1;
}
