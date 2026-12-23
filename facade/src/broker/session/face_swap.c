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

/* face_type may be id or path; compare basenames so veneer vs /…/veneer is a no-op. */
static const char *base_name(const char *p) {
	if (!p) return NULL;
	const char *s = strrchr(p, '/');
	return s ? s + 1 : p;
}

static int same_face(const char *a, const char *b) {
	if (!a || !b) return 0;
	if (strcmp(a, b) == 0) return 1;
	return strcmp(base_name(a), base_name(b)) == 0;
}

int session_switch_face(facaded_t *m, const char *new_face_type,
                        const char *app_filter) {
	if (!m || !new_face_type) return -1;

	int matched = 0;
	int swapped = 0;

	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		if (!session_matches_filter(s, app_filter)) continue;
		matched++;

		/* Session sticks to the swap target so later close+REGISTER
		 * (blueprint reload) inherits rapture/veneer, not the registry face. */
		if (!s->face_type || !same_face(s->face_type, new_face_type)) {
			free(s->face_type);
			s->face_type = strdup(new_face_type);
		}

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (sm_state(&surf->sm) != SURFACE_RUNNING) continue;
			if (!surf->face_type) continue;
			/* Already on the target face — success no-op, not a failure. */
			if (same_face(surf->face_type, new_face_type)) continue;
			/* External seat (TAKE/GIVEN) owns this surface — a global
			 * switch must not hijack it or leave stale external state. */
			if (surf->external_handle >= 0) {
				log_info("SWITCH: skip s%u/%u — external seat handle=%d",
				         s->id, surf->id, surf->external_handle);
				continue;
			}

			log_info("BRK SWITCH: session %u surface %u app='%s' id='%s' from '%s' to '%s'",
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

	log_info("SWITCH: matched=%d swapped=%d → '%s' (filter='%s')",
	         matched, swapped, new_face_type,
	         (app_filter && app_filter[0]) ? app_filter : "*");
	/* matched>0 + swapped==0 = already on that face (or mid-replace).
	 * Only "no session matched the filter" is an error. */
	return matched > 0 ? 0 : -1;
}
