/* face_handlers.c */
/* FACE protocol: FACE_HELLO, FACE_READY, FACE_DISCONNECT */

#include "session.h"
#include "../internal.h"
#include "../spawn.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>

/* --- FACE disconnect handler (FACE crash + recovery) --- */

int facaded_handle_face_disconnect(facaded_t *m, int handle) {
	if (!m) return -1;

	facade_face_t *f = NULL;
	for (uint32_t i = 0; i < m->face_count; i++) {
		if (m->faces[i].face_handle == handle) {
			f = &m->faces[i];
			break;
		}
	}

	if (!f) {
		log_warn("DISCONNECT: unknown FACE handle %d", handle);
		return 0;
	}

	log_info("FACE_DISCONNECT: face='%s' pid=%d (exit or disconnect)", f->face_type, f->face_pid);

	char *crash_face_type = f->face_type ? strdup(f->face_type) : NULL;
	uint32_t crash_face_idx = (uint32_t)(f - m->faces);

	/* Clean up the dead face entry BEFORE respawning.
	 * spawn.c:face_find() must NOT find this stale entry,
	 * or it gets reused then immediately zeroed — killing
	 * the new face_pid and causing an infinite respawn loop. */
	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));

	/* Find all surfaces using this face */
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (sm_state(&surf->sm) == SURFACE_DEAD) continue;
			if (surf->face_idx != crash_face_idx) continue;

			log_info("FACE_DISCONNECT: session %u surface %u app='%s' state=%d",
			         s->id, surf->id, s->app_name, sm_state(&surf->sm));

			if (sm_state(&surf->sm) == SURFACE_CLOSING) {
				log_info("FACE_DISCONNECT: session %u surface %u app='%s' — CLOSING state, not respawning",
				         s->id, surf->id, s->app_name);
				sm_run(&surf->sm, SURFACE_EV_FACE_DISCONNECT);
				free(surf->switch_face_type);
				surf->switch_face_type = NULL;
			} else if (sm_state(&surf->sm) == SURFACE_RUNNING && crash_face_type) {
				log_info("FACE_DISCONNECT: session %u surface %u app='%s' — respawning face '%s'",
				         s->id, surf->id, s->app_name, crash_face_type);
				surf->switch_face_type = strdup(crash_face_type);
				sm_run(&surf->sm, SURFACE_EV_FACE_DISCONNECT);
				surf->face_idx = UINT32_MAX;
				surf->face_handle = -1;
				if (facade_spawn_face(m, s, surf) < 0) {
					log_error("FACE_DISCONNECT: respawn failed for session %u surface %u", s->id, surf->id);
				msg_buf_t msg = msg_begin(CMD_FACE_CRASHED, 0, 0);
				msg_send(m->bind_srv, s->app_handle, &msg);
				sm_run(&surf->sm, SURFACE_EV_FACE_DISCONNECT);
				free(surf->switch_face_type);
				surf->switch_face_type = NULL;
				}
			} else {
				log_info("FACE_DISCONNECT: session %u surface %u app='%s' — not running, marking dead",
				         s->id, surf->id, s->app_name);
			sm_run(&surf->sm, SURFACE_EV_FACE_DISCONNECT);
			}
		}
	}

	free(crash_face_type);

	return 0;
}

/* --- FACE_HELLO handler --- */

int facaded_handle_face_hello(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;

	if (off + 4 > len) return -1;
	uint32_t session_id = unpack_u32(payload + off);
	off += 4;

	const char *uri = read_str(payload, len, &off);
	if (!uri) {
		log_warn("FACE_HELLO: missing URI for session %u", session_id);
		return -1;
	}

	facade_session_t *s = session_find(m, session_id);
	if (!s) {
		log_warn("FACE_HELLO: unknown session %u", session_id);
		free((char *)uri);
		return -1;
	}

	/* Find the surface waiting for this face */
	facade_surface_t *surf = NULL;
	for (uint32_t i = 0; i < s->surface_count; i++) {
		if (sm_state(&s->surfaces[i].sm) == SURFACE_WAITING_FACE) {
			surf = &s->surfaces[i];
			break;
		}
	}

	if (!surf) {
		log_warn("FACE_HELLO: no surface waiting for session %u", session_id);
		free((char *)uri);
		return -1;
	}

	surf->face_handle = handle;
	sm_run(&surf->sm, SURFACE_EV_FACE_HELLO);

	const char *face_type = surf->face_type ? surf->face_type : m->default_face;
	facade_face_t *f = face_find(m, face_type);
	if (!f) {
		f = face_alloc(m);
		f->face_type = strdup(face_type ? face_type : "default");
	}
	f->face_handle = handle;
	f->face_uri = strdup(uri);
	f->ref_count++;

	if (off + 1 <= len) {
		f->style_dialect_count = payload[off++];
		if (f->style_dialect_count > 4) f->style_dialect_count = 4;
		for (uint8_t i = 0; i < f->style_dialect_count && off < len; i++)
			f->style_dialects[i] = payload[off++];
		log_debug("FACE_HELLO: session %u surface %u face dialects [%d,%d,%d,%d] count=%d",
		          s->id, surf->id, f->style_dialects[0], f->style_dialects[1],
		          f->style_dialects[2], f->style_dialects[3], f->style_dialect_count);
	}

	if (m->config && m->config->quic_psk && m->config->quic_psk[0]) {
		const char *client_psk = read_str(payload, len, &off);
		if (!client_psk || strcmp(client_psk, m->config->quic_psk) != 0) {
			log_warn("FACE_HELLO: session %u PSK auth failed", s->id);
			free((char *)client_psk);
			free((char *)uri);
			free(f->face_type);
			free(f->face_uri);
			memset(f, 0, sizeof(*f));
			surface_free(surf);
			return -1;
		}
		free((char *)client_psk);
		log_debug("FACE_HELLO: session %u PSK auth OK", s->id);
	}

	surf->face_idx = (uint32_t)(f - m->faces);

	log_info("FACE_HELLO: session %u surface %u face='%s' uri='%s' pid=%d",
	         s->id, surf->id, f->face_type, uri, f->face_pid);

	free((char *)uri);

	return resolve_and_send_surface(m, surf, f);
}

/* --- FACE_READY handler --- */

int facaded_handle_face_ready(facaded_t *m, int handle,
                              uint32_t surface_id) {
	(void)handle;

	facade_surface_t *surf = surface_find_by_id(m, surface_id);
	if (!surf) {
		log_warn("FACE_READY: no surface for id %u", surface_id);
		return -1;
	}

	if (sm_state(&surf->sm) != SURFACE_WAITING_READY) {
		log_warn("FACE_READY: surface %u not waiting (state=%d)", surface_id, sm_state(&surf->sm));
		return -1;
	}

	sm_run(&surf->sm, SURFACE_EV_FACE_READY);

	/* Find parent session */
	facade_session_t *s = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].surfaces) {
			for (uint32_t j = 0; j < m->sessions[i].surface_count; j++) {
				if (&m->sessions[i].surfaces[j] == surf) {
					s = &m->sessions[i];
					break;
				}
			}
		}
		if (s) break;
	}

	log_info("FACE_READY: session %u surface %u ready", s ? s->id : 0, surface_id);

	if (surf->face_idx >= m->face_count) return -1;
	facade_face_t *f = &m->faces[surf->face_idx];
	if (!f->face_uri) return -1;

	if (surf->switch_face_type) {
		log_info("FACE_READY: session %u surface %u swapping to '%s', sending OK_SURFACE uri='%s'",
		         s ? s->id : 0, surface_id, surf->switch_face_type, f->face_uri);
		msg_buf_t msg = msg_begin(CMD_OK_SURFACE, 0, (uint8_t)surface_id);
		msg_append_str(&msg, f->face_uri);
		free(surf->switch_face_type);
		surf->switch_face_type = NULL;
		return msg_send(m->bind_srv, s->app_handle, &msg);
	}

	msg_buf_t msg = msg_begin(CMD_OK_SURFACE, 0, (uint8_t)surface_id);
	msg_append_str(&msg, f->face_uri);
	return msg_send(m->bind_srv, s->app_handle, &msg);
}

/* --- FACE CLOSE handler (face wants to close its surface) --- */
/* Three-body protocol:
 * 1. Face sends CLOSE(sub=REQ)
 * 2. facaded sets SURFACE_CLOSING, sends LAST_SURFACE to app
 * 3. App responds with QUIT or REGISTER
 * 4. facaded sends CLOSE(sub=ACK) to face (QUIT) or NEW_SURFACE (REGISTER)
 * 5. Face exits or renders new tree
 */

int facaded_handle_face_close(facaded_t *m, int handle,
                               uint16_t surface_id) {
	(void)handle;
	facade_surface_t *surf = surface_find_by_id(m, surface_id);
	if (!surf) {
		log_warn("FACE_CLOSE: no surface %u", surface_id);
		return 0;
	}

	log_info("FACE_CLOSE: surface %u close requested, entering CLOSING state", surface_id);
	sm_run(&surf->sm, SURFACE_EV_FACE_CLOSE);
	surf->close_deadline = time(NULL) + 5; /* 5 second timeout for app decision */

	/* Find parent session */
	facade_session_t *s = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		for (uint32_t j = 0; j < m->sessions[i].surface_count; j++) {
			if (&m->sessions[i].surfaces[j] == surf) {
				s = &m->sessions[i];
				break;
			}
		}
		if (s) break;
	}

	if (!s) {
		log_warn("FACE_CLOSE: no session for surface %u, sending ACK anyway", surface_id);
		msg_buf_t ack = msg_begin(CMD_CLOSE_ACK, 0, (uint8_t)surface_id);
		msg_send(m->face_srv, handle, &ack);
		sm_set_state(&surf->sm, SURFACE_DEAD);
		return 0;
	}

	/* Count running surfaces for this session */
	uint32_t running = 0;
	for (uint32_t i = 0; i < s->surface_count; i++) {
		if (sm_state(&s->surfaces[i].sm) == SURFACE_RUNNING ||
		    sm_state(&s->surfaces[i].sm) == SURFACE_CLOSING)
			running++;
	}

	/* Send LAST_SURFACE to app — asks whether to quit or create new surface */
	msg_buf_t msg = msg_begin(CMD_LAST_SURFACE, 0, (uint8_t)surface_id);
	msg_append_u32(&msg, running);
	msg_send(m->bind_srv, s->app_handle, &msg);
	log_info("FACE_CLOSE: sent LAST_SURFACE to app '%s' for surface %u (running=%u)",
	         s->app_name, surface_id, running);

	return 0;
}
