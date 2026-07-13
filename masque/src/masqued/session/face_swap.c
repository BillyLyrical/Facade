/* face_swap.c */
/* Hot reload: facade swapping at runtime */

#include "session.h"
#include "../internal.h"
#include "../spawn.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

int session_switch_facade(masqued_t *m, const char *new_face_type) {
	if (!m || !new_face_type) return -1;

	int swapped = 0;

	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		if (s->state != SESSION_RUNNING) continue;
		if (!s->face_type) continue;
		if (strcmp(s->face_type, new_face_type) == 0) continue;

		log_info("SWITCH: session %u app='%s' from '%s' to '%s'",
		         s->id, s->app_name, s->face_type, new_face_type);

		free(s->switch_face_type);
		s->switch_face_type = strdup(new_face_type);

		uint32_t old_face_idx = s->face_idx;

		masque_face_t *f = face_find(m, new_face_type);
		if (!f) {
			char *old_type = s->face_type;
			s->face_type = strdup(new_face_type);
			if (masque_spawn_face(m, s) < 0) {
				log_error("SWITCH: failed to spawn '%s'", new_face_type);
				free(s->face_type);
				s->face_type = old_type;
				free(s->switch_face_type);
				s->switch_face_type = NULL;
				continue;
			}
			free(s->face_type);
			s->face_type = old_type;
		} else {
			s->face_idx = (uint32_t)(f - m->faces);
			s->face_handle = f->face_handle;
			f->ref_count++;
			resolve_and_send_surface(m, s, f);
		}

		if (old_face_idx != UINT32_MAX && old_face_idx < m->face_count) {
			masque_face_t *old = &m->faces[old_face_idx];
			if (old->ref_count > 0) old->ref_count--;
			if (old->ref_count == 0 && old->face_pid > 0) {
				log_info("SWITCH: killing old face pid=%d (no more users)", old->face_pid);
				kill(old->face_pid, SIGTERM);
				free(old->face_type);
				free(old->face_uri);
				memset(old, 0, sizeof(*old));
			}
		}

		swapped++;
	}

	log_info("SWITCH: %d sessions switched to '%s'", swapped, new_face_type);
	return swapped > 0 ? 0 : -1;
}
