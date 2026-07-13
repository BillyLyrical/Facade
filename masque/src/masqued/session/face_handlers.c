/* face_handlers.c */
/* FACE protocol: FACE_HELLO, FACE_READY, FACE_DISCONNECT */

#include "session.h"
#include "../internal.h"
#include "../spawn.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

/* --- FACE disconnect handler (FACE crash + recovery) --- */

int masqued_handle_face_disconnect(masqued_t *m, int handle) {
	if (!m) return -1;

	masque_face_t *f = NULL;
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

	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		if (s->state != SESSION_DEAD && s->face_idx == crash_face_idx) {
			if (s->state == SESSION_RUNNING && crash_face_type) {
				log_info("FACE_DISCONNECT: session %u app='%s' — respawning face '%s'",
				         s->id, s->app_name, crash_face_type);
				s->switch_face_type = strdup(crash_face_type);
				s->state = SESSION_WAITING_FACE;
				s->face_idx = UINT32_MAX;
				s->face_handle = -1;
				if (masque_spawn_face(m, s) < 0) {
					log_error("FACE_DISCONNECT: respawn failed for session %u", s->id);
					msg_buf_t msg = msg_begin(MSG_FACE_CRASHED, 0);
					msg_send(m->bind_srv, s->app_handle, &msg);
					s->state = SESSION_DEAD;
					free(s->switch_face_type);
					s->switch_face_type = NULL;
				}
			} else {
				log_info("FACE_DISCONNECT: session %u app='%s' — not running, marking dead",
				         s->id, s->app_name);
				msg_buf_t msg = msg_begin(MSG_FACE_CRASHED, 0);
				msg_send(m->bind_srv, s->app_handle, &msg);
				s->state = SESSION_DEAD;
			}
		}
	}

	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));
	free(crash_face_type);

	return 0;
}

/* --- FACE_HELLO handler --- */

int masqued_handle_face_hello(masqued_t *m, int handle,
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

	masque_session_t *s = session_find(m, session_id);
	if (!s) {
		log_warn("FACE_HELLO: unknown session %u", session_id);
		free((char *)uri);
		return -1;
	}

	s->face_handle = handle;
	s->state = SESSION_WAITING_READY;

	const char *face_type = s->face_type ? s->face_type : m->default_facade;
	masque_face_t *f = face_find(m, face_type);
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
		log_debug("FACE_HELLO: session %u face dialects [%d,%d,%d,%d] count=%d",
		          s->id, f->style_dialects[0], f->style_dialects[1],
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
			session_free(s);
			return -1;
		}
		free((char *)client_psk);
		log_debug("FACE_HELLO: session %u PSK auth OK", s->id);
	}

	s->face_idx = (uint32_t)(f - m->faces);

	log_info("FACE_HELLO: session %u face='%s' uri='%s' pid=%d",
	         s->id, f->face_type, uri, f->face_pid);

	free((char *)uri);

	return resolve_and_send_surface(m, s, f);
}

/* --- FACE_READY handler --- */

int masqued_handle_face_ready(masqued_t *m, int handle,
                              uint16_t surface_id) {
	(void)handle;

	masque_session_t *s = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].surface_id == surface_id &&
		    m->sessions[i].state == SESSION_WAITING_READY) {
			s = &m->sessions[i];
			break;
		}
	}

	if (!s) {
		log_warn("FACE_READY: no session for surface %u", surface_id);
		return -1;
	}

	s->state = SESSION_RUNNING;
	log_info("FACE_READY: session %u surface %u ready", s->id, surface_id);

	if (s->face_idx >= m->face_count) return -1;
	masque_face_t *f = &m->faces[s->face_idx];
	if (!f->face_uri) return -1;

	if (s->switch_face_type) {
		log_info("FACE_READY: session %u swapping to '%s', sending MSG_RECONNECT uri='%s'",
		         s->id, s->switch_face_type, f->face_uri);
		msg_buf_t msg = msg_begin(MSG_RECONNECT, 0);
		msg_append_str(&msg, f->face_uri);
		free(s->switch_face_type);
		s->switch_face_type = NULL;
		return msg_send(m->bind_srv, s->app_handle, &msg);
	}

	msg_buf_t msg = msg_begin(MSG_OK_SURFACE, surface_id);
	msg_append_str(&msg, f->face_uri);
	return msg_send(m->bind_srv, s->app_handle, &msg);
}
