/* session.c */
/* Session lifecycle: create, track, destroy + BIND protocol handlers */

#include "session.h"
#include "../internal.h"
#include "../spawn.h"
#include "../blueprint/blueprint.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

/* --- Session management --- */

masque_session_t *session_alloc(masqued_t *m) {
	/* Reuse dead slot if available */
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].state == SESSION_DEAD) {
			masque_session_t *s = &m->sessions[i];
			memset(s, 0, sizeof(*s));
			s->face_idx = UINT32_MAX;
			s->id = m->next_session_id++;
			s->state = SESSION_INIT;
			return s;
		}
	}

	/* No dead slot — grow array */
	if (m->session_count >= m->session_cap) {
		uint32_t cap = m->session_cap ? m->session_cap * 2 : 16;
		masque_session_t *tmp = realloc(m->sessions, cap * sizeof(masque_session_t));
		if (!tmp) return NULL;
		m->sessions = tmp;
		m->session_cap = cap;
	}
	masque_session_t *s = &m->sessions[m->session_count++];
	memset(s, 0, sizeof(*s));
	s->face_idx = UINT32_MAX;
	s->id = m->next_session_id++;
	s->state = SESSION_INIT;
	return s;
}

masque_session_t *session_find(masqued_t *m, uint32_t id) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].id == id && m->sessions[i].state != SESSION_DEAD)
			return &m->sessions[i];
	}
	return NULL;
}

masque_session_t *session_find_by_handle(masqued_t *m, int handle) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].state != SESSION_DEAD)
			return &m->sessions[i];
	}
	return NULL;
}

void session_free(masque_session_t *s) {
	free(s->app_name);
	free(s->app_identity);
	free(s->bp_name);
	free(s->bp_text);
	free(s->bp_path);
	free(s->face_type);
	free(s->switch_face_type);
	memset(s, 0, sizeof(*s));
	s->state = SESSION_DEAD;
	s->face_idx = UINT32_MAX;
}

/* --- FACE management --- */

masque_face_t *face_find(masqued_t *m, const char *face_type) {
	for (uint32_t i = 0; i < m->face_count; i++) {
		if (m->faces[i].face_type && strcmp(m->faces[i].face_type, face_type) == 0)
			return &m->faces[i];
	}
	return NULL;
}

masque_face_t *face_alloc(masqued_t *m) {
	if (m->face_count >= m->face_cap) {
		uint32_t cap = m->face_cap ? m->face_cap * 2 : 8;
		masque_face_t *tmp = realloc(m->faces, cap * sizeof(masque_face_t));
		if (!tmp) return NULL;
		m->faces = tmp;
		m->face_cap = cap;
	}
	masque_face_t *f = &m->faces[m->face_count++];
	memset(f, 0, sizeof(*f));
	return f;
}

/* --- HELLO handler --- */

int masqued_handle_hello(masqued_t *m, int handle,
                         const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;

	const char *name = read_str(payload, len, &off);
	if (!name) {
		log_warn("HELLO: missing app name");
		return -1;
	}

	if (off + 1 > len) { free((char *)name); return -1; }
	uint8_t flags = payload[off];

	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].state != SESSION_DEAD) {
			log_warn("HELLO: client %d already registered", handle);
			free((char *)name);
			return -1;
		}
	}

	masque_session_t *s = session_alloc(m);
	if (!s) { free((char *)name); return -1; }

	s->app_handle = handle;
	s->app_name = (char *)name;
	s->is_admin = (flags & HELLO_FLAG_ADMIN) ? 1 : 0;

	int pid = 0;
	if (ipc_server_get_peer_pid(m->bind_srv, handle, &pid) == 0 && pid > 0) {
		s->app_pid = pid;
		s->app_identity = bp_compute_identity(s->app_name, pid);
	}
	if (!s->app_identity) {
		s->app_identity = strdup(s->app_name);
		log_warn("HELLO: no PID for session %u, using name-only identity '%s'",
		         s->id, s->app_identity);
	}

	if (s->is_admin && m->config) {
		if (!config_admin_allowed(m->config, s->app_name)) {
			log_warn("HELLO: admin rejected for '%s'", s->app_name);
			s->is_admin = 0;
		}
	}

	s->state = SESSION_WAITING_FACE;
	log_info("HELLO: session %u app='%s' identity='%s' admin=%d pid=%d",
	         s->id, s->app_name, s->app_identity, s->is_admin, s->app_pid);

	msg_buf_t msg = msg_begin(MSG_OK_GET_READY, 0);
	msg_append_u32(&msg, s->id);
	return msg_send(m->bind_srv, handle, &msg);
}

/* --- REGISTER handler --- */

int masqued_handle_register(masqued_t *m, int handle,
                            const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	masque_session_t *s = session_find_by_handle(m, handle);
	if (!s) {
		log_warn("REGISTER: no session for client %d", handle);
		return -1;
	}

	uint16_t off = 0;

	const char *bp = read_str(payload, len, &off);
	if (bp) {
		if (strchr(bp, '/') || strchr(bp, '\n') || strchr(bp, '[')) {
			s->bp_text = strdup(bp);
			log_debug("REGISTER: session %u blueprint=text (%zu bytes)",
			          s->id, strlen(bp));
		} else {
			s->bp_name = strdup(bp);
			log_debug("REGISTER: session %u blueprint='%s'", s->id, bp);
		}
		free((char *)bp);
	}

	s->state = SESSION_WAITING_FACE;
	log_debug("REGISTER: session %u blueprint='%s'",
	          s->id, s->bp_name ? s->bp_name : "(text)");

	const char *face_type = m->default_facade;
	char *logic_facade = bp_app_facade(m->store, s->app_name);
	if (logic_facade) {
		face_type = logic_facade;
		log_debug("REGISTER: session %u using per-app facade '%s'", s->id, face_type);
	}
	s->face_type = strdup(face_type);
	free(logic_facade);

	if (!face_find(m, face_type)) {
		if (masque_spawn_face(m, s) < 0) {
			log_error("REGISTER: failed to spawn FACE");
			msg_buf_t err = msg_begin(MSG_ERROR, 0);
			msg_append_str(&err, "failed to spawn facade");
			msg_send(m->bind_srv, handle, &err);
			return -1;
		}
	} else {
		masque_face_t *f = face_find(m, face_type);
		s->face_idx = (uint32_t)(f - m->faces);
		s->face_handle = f->face_handle;
		s->state = SESSION_WAITING_READY;
		f->ref_count++;
		log_info("REGISTER: session %u reusing FACE '%s' (ref_count=%u)",
		         s->id, face_type, f->ref_count);
		return resolve_and_send_surface(m, s, f);
	}

	return 0;
}

/* --- QUIT handler --- */

int masqued_handle_quit(masqued_t *m, int handle) {
	if (!m) return -1;

	masque_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	log_info("QUIT: session %u app='%s'", s->id, s->app_name);

	if (s->face_idx != UINT32_MAX && s->face_idx < m->face_count) {
		masque_face_t *f = &m->faces[s->face_idx];
		if (f->face_pid > 0 && s->surface_id > 0) {
			msg_buf_t msg = msg_begin(MSG_CLOSE_SURFACE, s->surface_id);
			msg_send(m->face_srv, f->face_handle, &msg);
			log_debug("QUIT: sent CLOSE_SURFACE %u to FACE pid=%d", s->surface_id, f->face_pid);
		}

		if (f->ref_count > 0) f->ref_count--;

		if (f->ref_count == 0 && f->face_pid > 0) {
			log_info("QUIT: killing FACE pid=%d (no more users)", f->face_pid);
			kill(f->face_pid, SIGTERM);
			free(f->face_type);
			free(f->face_uri);
			memset(f, 0, sizeof(*f));
		}
	}

	session_free(s);
	return 0;
}

/* --- App disconnect handler (crash or ungraceful exit) --- */

int masqued_handle_disconnect(masqued_t *m, int handle) {
	if (!m) return -1;

	masque_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	log_info("DISCONNECT: session %u app='%s' (exit or ungraceful disconnect)", s->id, s->app_name);

	if (s->face_idx != UINT32_MAX && s->face_idx < m->face_count) {
		masque_face_t *f = &m->faces[s->face_idx];
		if (f->face_pid > 0 && s->surface_id > 0) {
			msg_buf_t msg = msg_begin(MSG_CLOSE_SURFACE, s->surface_id);
			msg_send(m->face_srv, f->face_handle, &msg);
			log_debug("DISCONNECT: sent CLOSE_SURFACE %u to FACE pid=%d", s->surface_id, f->face_pid);
		}

		if (f->ref_count > 0) f->ref_count--;

		if (f->ref_count == 0 && f->face_pid > 0) {
			log_info("DISCONNECT: killing FACE pid=%d (no more users)", f->face_pid);
			kill(f->face_pid, SIGTERM);
			free(f->face_type);
			free(f->face_uri);
			memset(f, 0, sizeof(*f));
		}
	}

	session_free(s);
	return 0;
}
