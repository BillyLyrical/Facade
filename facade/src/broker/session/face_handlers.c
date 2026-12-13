/* face_handlers.c */
/* FACE protocol: FACE_HELLO, FACE_READY, FACE_DISCONNECT */

#include "session.h"
#include "../lifecycle/crash.h"
#include "../lifecycle/teardown.h"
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

	log_info("FACE_DISCONNECT: face='%s' pid=%d (exit or disconnect)",
	         f->face_type, f->face_pid);

	char *crash_face_type = f->face_type ? strdup(f->face_type) : NULL;
	uint32_t crash_face_idx = (uint32_t)(f - m->faces);

	/* Clear the dead face entry BEFORE respawning.
	 * spawn.c:face_find() must NOT find this stale entry,
	 * or it gets reused then immediately zeroed — killing
	 * the new face_pid and causing an infinite respawn loop. */
	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));

	/* Phase 6: recovery lives in lifecycle/crash.c (REASON_FACE_RESTARTED). */
	lifecycle_face_crash_recover(m, crash_face_idx, crash_face_type);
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

	/* Find the surface waiting for this face (startup or replace spawn) */
	facade_surface_t *surf = NULL;
	for (uint32_t i = 0; i < s->surface_count; i++) {
		uint8_t st = sm_state(&s->surfaces[i].sm);
		if (st == SURFACE_WAITING_FACE || st == SURFACE_REPLACING) {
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
		if (!f) {
			log_error("FACE_HELLO: face_alloc failed for session %u", session_id);
			free((char *)uri);
			return -1;
		}
		f->face_type = strdup(face_type ? face_type : "default");
	}
	f->face_handle = handle;
	free(f->face_uri);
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
/* Entry action sends OK_SURFACE / finishes REPLACING (lifecycle/surface_sm.c). */

int facaded_handle_face_ready(facaded_t *m, int handle,
                              uint32_t session_id, uint32_t surface_id) {
	(void)handle;
	(void)m;

	/* Topology A: window is (session, surface) — never a global id. */
	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf) {
		log_warn("FACE_READY: no surface s%u/%u", session_id, surface_id);
		return -1;
	}

	if (sm_state(&surf->sm) != SURFACE_WAITING_READY &&
	    sm_state(&surf->sm) != SURFACE_REPLACING) {
		log_warn("FACE_READY: s%u/%u not waiting (state=%d)",
		         session_id, surface_id, sm_state(&surf->sm));
		return -1;
	}

	return sm_run(&surf->sm, SURFACE_EV_FACE_READY);
}

/* --- FACE CLOSE handler --- */
/* CLOSING entry action arms grace and sends CMD_SURFACE_CLOSED. */

int facaded_handle_face_close(facaded_t *m, int handle,
                               uint32_t session_id, uint16_t surface_id,
                               uint8_t reason) {
	(void)handle;
	facade_surface_t *surf = surface_find(m, session_id, surface_id);
	if (!surf) {
		log_warn("FACE_CLOSE: no surface s%u/%u", session_id, surface_id);
		return 0;
	}

	log_info("FACE_CLOSE: surface %u close requested reason=%s",
	         surface_id, reason_name(reason));
	surf->close_reason = reason;
	return sm_run(&surf->sm, SURFACE_EV_FACE_CLOSE);
}
