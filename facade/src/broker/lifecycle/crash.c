/* crash.c — face/app crash recovery (Phase 6) */

#include "crash.h"
#include "replace.h"
#include "surface_sm.h"
#include "teardown.h"
#include "../session/session.h"
#include "../internal.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

void lifecycle_face_crash_recover(facaded_t *m, uint32_t crash_face_idx,
                                  const char *crash_face_type)
{
	if (!m) return;

	log_info("CRASH: face idx=%u type='%s' — recovering surfaces",
	         crash_face_idx, crash_face_type ? crash_face_type : "?");

	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (sm_state(&surf->sm) == SURFACE_DEAD) continue;
			if (surf->face_idx != crash_face_idx) continue;

			uint8_t st = sm_state(&surf->sm);
			log_info("CRASH: session %u surface %u app='%s' state=%u",
			         s->id, surf->id, s->app_name, st);

			if (st == SURFACE_RUNNING || st == SURFACE_REPLACING) {
				/* Same face type; no switch_face_type (that is swap-only).
				 * surf->face_type is authoritative — attach_drop_external
				 * already restored prev_face_type for a dropped external
				 * seat, and a real face crash keeps its own type. Do not
				 * clobber it with crash_face_type (that re-targets a TAKE
				 * restore back to facade-ctl and the surface sticks). */
				free(surf->switch_face_type);
				surf->switch_face_type = NULL;
				surf->replace_reason = REASON_FACE_RESTARTED;
				surf->replace_old_face_idx = UINT32_MAX; /* old face is gone */
				surf->face_idx = UINT32_MAX;
				surf->face_handle = -1;
				/* RUNNING → REPLACING via FACE_DISCONNECT; if already
				 * REPLACING, re-fire REPLACE to respawn. */
				if (st == SURFACE_RUNNING)
					sm_run(&surf->sm, SURFACE_EV_FACE_DISCONNECT);
				else
					sm_run(&surf->sm, SURFACE_EV_REPLACE);
			} else {
				/* Closing / half-built: do not resurrect. */
				sm_run(&surf->sm, SURFACE_EV_FACE_DISCONNECT);
			}
		}
	}
}
