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
#include <sys/wait.h>
#include <time.h>

/* --- Surface SM handlers --- */

static int surf_sm_on_register(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_handle_register before sm_run */
	return 0;
}

static int surf_sm_on_face_hello(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_handle_face_hello before sm_run */
	return 0;
}

static int surf_sm_on_face_ready(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_handle_face_ready before sm_run */
	return 0;
}

static int surf_sm_on_face_close(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_handle_face_close before sm_run */
	return 0;
}

static int surf_sm_on_app_quit(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_handle_quit/disconnect before sm_run */
	return 0;
}

static int surf_sm_on_timeout(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_poll timeout check before sm_run */
	return 0;
}

static int surf_sm_on_face_disconnect(void *ctx, uint8_t event) {
	(void)event;
	facade_surface_t *surf = ctx;
	/* Work done in facaded_handle_face_disconnect before sm_run */
	return 0;
}

/* --- Surface SM table --- */

const char *surface_state_names[] = {
	[SURFACE_INIT]          = "INIT",
	[SURFACE_WAITING_FACE]  = "WAITING_FACE",
	[SURFACE_WAITING_READY] = "WAITING_READY",
	[SURFACE_RUNNING]       = "RUNNING",
	[SURFACE_CLOSING]       = "CLOSING",
	[SURFACE_DEAD]          = "DEAD",
};

const char *surface_event_names[] = {
	[SURFACE_EV_REGISTER]        = "REGISTER",
	[SURFACE_EV_FACE_HELLO]      = "FACE_HELLO",
	[SURFACE_EV_FACE_READY]      = "FACE_READY",
	[SURFACE_EV_FACE_CLOSE]      = "FACE_CLOSE",
	[SURFACE_EV_APP_QUIT]        = "APP_QUIT",
	[SURFACE_EV_APP_REGISTER]    = "APP_REGISTER",
	[SURFACE_EV_TIMEOUT]         = "TIMEOUT",
	[SURFACE_EV_FACE_DISCONNECT] = "FACE_DISCONNECT",
};

const sm_transition_t surface_sm_table[6][SURFACE_EV_COUNT] = {
	[SURFACE_INIT] = {
		[SURFACE_EV_REGISTER] = { surf_sm_on_register, SURFACE_WAITING_FACE },
	},
	[SURFACE_WAITING_FACE] = {
		[SURFACE_EV_FACE_HELLO]    = { surf_sm_on_face_hello, SURFACE_WAITING_READY },
		[SURFACE_EV_FACE_DISCONNECT] = { surf_sm_on_face_disconnect, SURFACE_DEAD },
	},
	[SURFACE_WAITING_READY] = {
		[SURFACE_EV_FACE_READY] = { surf_sm_on_face_ready, SURFACE_RUNNING },
		[SURFACE_EV_FACE_DISCONNECT] = { surf_sm_on_face_disconnect, SURFACE_DEAD },
	},
	[SURFACE_RUNNING] = {
		[SURFACE_EV_FACE_CLOSE]     = { surf_sm_on_face_close, SURFACE_CLOSING },
		[SURFACE_EV_APP_QUIT]       = { surf_sm_on_app_quit, SURFACE_DEAD },
		[SURFACE_EV_FACE_DISCONNECT] = { surf_sm_on_face_disconnect, SURFACE_WAITING_FACE },
	},
	[SURFACE_CLOSING] = {
		[SURFACE_EV_APP_QUIT]       = { surf_sm_on_app_quit, SURFACE_DEAD },
		[SURFACE_EV_APP_REGISTER]   = { surf_sm_on_register, SURFACE_WAITING_READY },
		[SURFACE_EV_TIMEOUT]        = { surf_sm_on_timeout, SURFACE_DEAD },
		[SURFACE_EV_FACE_DISCONNECT] = { surf_sm_on_face_disconnect, SURFACE_DEAD },
	},
};

/* --- Surface management --- */

facade_surface_t *surface_alloc(facade_session_t *s) {
	/* Reuse dead slot if available */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		if (sm_state(&s->surfaces[i].sm) == SURFACE_DEAD) {
			facade_surface_t *surf = &s->surfaces[i];
			memset(surf, 0, sizeof(*surf));
			surf->face_idx = UINT32_MAX;
			surf->id = 0; /* caller assigns */
			sm_init_at(&surf->sm, &surface_sm_table[0][0], 6, SURFACE_EV_COUNT, surf, SURFACE_INIT);
			sm_set_names(&surf->sm, surface_state_names, surface_event_names);
			return surf;
		}
	}

	/* No dead slot — grow array */
	if (s->surface_count >= s->surface_cap) {
		uint32_t cap = s->surface_cap ? s->surface_cap * 2 : 4;
		facade_surface_t *tmp = realloc(s->surfaces, cap * sizeof(facade_surface_t));
		if (!tmp) return NULL;
		s->surfaces = tmp;
		s->surface_cap = cap;
	}
	facade_surface_t *surf = &s->surfaces[s->surface_count++];
	memset(surf, 0, sizeof(*surf));
	surf->face_idx = UINT32_MAX;
	sm_init_at(&surf->sm, &surface_sm_table[0][0], 6, SURFACE_EV_COUNT, surf, SURFACE_INIT);
	sm_set_names(&surf->sm, surface_state_names, surface_event_names);
	return surf;
}

facade_surface_t *surface_find_by_id(facaded_t *m, uint32_t surface_id) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (s->surfaces) {
			for (uint32_t j = 0; j < s->surface_count; j++) {
				if (s->surfaces[j].id == surface_id &&
				    sm_state(&s->surfaces[j].sm) != SURFACE_DEAD)
					return &s->surfaces[j];
			}
		}
	}
	return NULL;
}

facade_surface_t *surface_find_by_session(facade_session_t *s, uint32_t surface_id) {
	for (uint32_t i = 0; i < s->surface_count; i++) {
		if (s->surfaces[i].id == surface_id &&
		    sm_state(&s->surfaces[i].sm) != SURFACE_DEAD)
			return &s->surfaces[i];
	}
	return NULL;
}

void surface_free(facade_surface_t *surf) {
	free(surf->face_type);
	free(surf->bp_name);
	free(surf->bp_text);
	free(surf->bp_path);
	free(surf->switch_face_type);
	memset(surf, 0, sizeof(*surf));
	sm_set_state(&surf->sm, SURFACE_DEAD);
	surf->face_idx = UINT32_MAX;
}

/* --- Session management --- */

facade_session_t *session_alloc(facaded_t *m) {
	/* Reuse dead slot if available */
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].surfaces == NULL &&
		    m->sessions[i].app_handle == 0) {
			facade_session_t *s = &m->sessions[i];
			memset(s, 0, sizeof(*s));
			s->id = m->next_session_id++;
			return s;
		}
	}

	/* No dead slot — grow array */
	if (m->session_count >= m->session_cap) {
		uint32_t cap = m->session_cap ? m->session_cap * 2 : 16;
		facade_session_t *tmp = realloc(m->sessions, cap * sizeof(facade_session_t));
		if (!tmp) return NULL;
		m->sessions = tmp;
		m->session_cap = cap;
	}
	facade_session_t *s = &m->sessions[m->session_count++];
	memset(s, 0, sizeof(*s));
	s->id = m->next_session_id++;
	return s;
}

facade_session_t *session_find(facaded_t *m, uint32_t id) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].id == id && m->sessions[i].app_handle != 0)
			return &m->sessions[i];
	}
	return NULL;
}

facade_session_t *session_find_by_handle(facaded_t *m, int handle) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].app_handle != 0)
			return &m->sessions[i];
	}
	return NULL;
}

void session_free(facade_session_t *s) {
	/* Free all surfaces */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		surface_free(&s->surfaces[i]);
	}
	free(s->surfaces);

	free(s->app_name);
	free(s->app_identity);
	memset(s, 0, sizeof(*s));
}

/* --- FACE management --- */

facade_face_t *face_find(facaded_t *m, const char *face_type) {
	for (uint32_t i = 0; i < m->face_count; i++) {
		if (m->faces[i].face_type && strcmp(m->faces[i].face_type, face_type) == 0)
			return &m->faces[i];
	}
	return NULL;
}

facade_face_t *face_alloc(facaded_t *m) {
	if (m->face_count >= m->face_cap) {
		uint32_t cap = m->face_cap ? m->face_cap * 2 : 8;
		facade_face_t *tmp = realloc(m->faces, cap * sizeof(facade_face_t));
		if (!tmp) return NULL;
		m->faces = tmp;
		m->face_cap = cap;
	}
	facade_face_t *f = &m->faces[m->face_count++];
	memset(f, 0, sizeof(*f));
	return f;
}

/* --- HELLO handler --- */

int facaded_handle_hello(facaded_t *m, int handle,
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
		    m->sessions[i].app_handle != 0) {
			log_warn("HELLO: client %d already registered", handle);
			free((char *)name);
			return -1;
		}
	}

	facade_session_t *s = session_alloc(m);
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

	log_info("HELLO: session %u app='%s' identity='%s' admin=%d pid=%d",
	         s->id, s->app_name, s->app_identity, s->is_admin, s->app_pid);

	msg_buf_t msg = msg_begin(CMD_OK_HELLO, 0, 0);
	msg_append_u32(&msg, s->id);
	return msg_send(m->bind_srv, handle, &msg);
}

/* --- REGISTER handler --- */

int facaded_handle_register(facaded_t *m, int handle,
                            const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) {
		log_warn("REGISTER: no session for client %d", handle);
		return -1;
	}

	/* Allocate a new surface for this registration */
	facade_surface_t *surf = surface_alloc(s);
	if (!surf) {
		log_error("REGISTER: failed to allocate surface for session %u", s->id);
		return -1;
	}

	surf->id = m->next_surface_id++;

	uint16_t off = 0;

	const char *bp = read_str(payload, len, &off);
	if (bp) {
		if (strchr(bp, '/') || strchr(bp, '\n') || strchr(bp, '[')) {
			surf->bp_text = strdup(bp);
			log_debug("REGISTER: session %u surface %u blueprint=text (%zu bytes)",
			          s->id, surf->id, strlen(bp));
		} else {
			surf->bp_name = strdup(bp);
			log_debug("REGISTER: session %u surface %u blueprint='%s'",
			          s->id, surf->id, bp);
		}
		free((char *)bp);
	}

	sm_run(&surf->sm, SURFACE_EV_REGISTER);
	log_debug("REGISTER: session %u surface %u blueprint='%s'",
	          s->id, surf->id, surf->bp_name ? surf->bp_name : "(text)");

	const char *face_type = m->default_face;
	char *logic_face = bp_app_face(m->store, s->app_name);
	if (logic_face) {
		face_type = logic_face;
		log_debug("REGISTER: session %u surface %u using per-app face '%s'",
		          s->id, surf->id, face_type);
	}
	surf->face_type = strdup(face_type);
	free(logic_face);

	if (!face_find(m, face_type)) {
		if (facade_spawn_face(m, s, surf) < 0) {
			log_error("REGISTER: failed to spawn FACE");
			msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
			msg_append_str(&err, "failed to spawn face");
			msg_send(m->bind_srv, handle, &err);
			surface_free(surf);
			return -1;
		}
	} else {
		facade_face_t *f = face_find(m, face_type);
		surf->face_idx = (uint32_t)(f - m->faces);
		surf->face_handle = f->face_handle;
		/* Skip to WAITING_READY — face already exists, no spawn needed.
		 * SM doesn't model this shortcut; direct set is intentional. */
		sm_set_state(&surf->sm, SURFACE_WAITING_READY);
		f->ref_count++;
		f->kill_deadline = 0;
		log_info("REGISTER: session %u surface %u reusing FACE '%s' (ref_count=%u)",
		         s->id, surf->id, face_type, f->ref_count);
		return resolve_and_send_surface(m, surf, f);
	}

	return 0;
}

/* --- QUIT handler --- */

int facaded_handle_quit(facaded_t *m, int handle) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	log_info("QUIT: session %u app='%s'", s->id, s->app_name);

	/* Close all surfaces */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		facade_surface_t *surf = &s->surfaces[i];
		if (sm_state(&surf->sm) == SURFACE_DEAD) continue;

		if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count) {
			facade_face_t *f = &m->faces[surf->face_idx];

			if (sm_state(&surf->sm) == SURFACE_CLOSING) {
				/* App responded QUIT to LAST_SURFACE — send CLOSE_ACK to face */
				msg_buf_t ack = msg_begin(CMD_CLOSE_ACK, 0, (uint8_t)surf->id);
				msg_send(m->face_srv, f->face_handle, &ack);
				log_info("QUIT: sent CLOSE_ACK for CLOSING surface %u to FACE pid=%d", surf->id, f->face_pid);
			} else if (f->face_pid > 0 && surf->id > 0) {
				msg_buf_t msg = msg_begin(CMD_CLOSE, 0, (uint8_t)surf->id);
				msg_send(m->face_srv, f->face_handle, &msg);
				log_debug("QUIT: sent CLOSE %u to FACE pid=%d", surf->id, f->face_pid);
			}

			if (f->ref_count > 0) f->ref_count--;

			if (f->ref_count == 0 && f->face_pid > 0) {
				log_info("QUIT: face pid=%d scheduled cleanup in 3s", f->face_pid);
				f->kill_deadline = time(NULL) + 20;
			}
		}

		sm_run(&surf->sm, SURFACE_EV_APP_QUIT);
		surface_free(surf);
	}

	session_free(s);
	return 0;
}

/* --- App disconnect handler (crash or ungraceful exit) --- */

int facaded_handle_disconnect(facaded_t *m, int handle) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	log_info("DISCONNECT: session %u app='%s' (exit or ungraceful disconnect)", s->id, s->app_name);

	/* Close all surfaces */
	for (uint32_t i = 0; i < s->surface_count; i++) {
		facade_surface_t *surf = &s->surfaces[i];
		if (sm_state(&surf->sm) == SURFACE_DEAD) {
			log_debug("DISCONNECT: session %u surface %u already DEAD, skipping", s->id, surf->id);
			continue;
		}

		if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count) {
			facade_face_t *f = &m->faces[surf->face_idx];

			if (sm_state(&surf->sm) == SURFACE_CLOSING) {
				/* App disconnected during CLOSING — send CLOSE_ACK to face */
				msg_buf_t ack = msg_begin(CMD_CLOSE_ACK, 0, (uint8_t)surf->id);
				msg_send(m->face_srv, f->face_handle, &ack);
				log_info("DISCONNECT: sent CLOSE_ACK for CLOSING surface %u to FACE pid=%d", surf->id, f->face_pid);
			} else if (f->face_pid > 0 && surf->id > 0) {
				msg_buf_t msg = msg_begin(CMD_CLOSE, 0, (uint8_t)surf->id);
				msg_send(m->face_srv, f->face_handle, &msg);
				log_debug("DISCONNECT: sent CLOSE %u to FACE pid=%d", surf->id, f->face_pid);
			}

			if (f->ref_count > 0) f->ref_count--;
			log_debug("DISCONNECT: face %d ref_count now %d", surf->face_idx, f->ref_count);

			if (f->ref_count == 0 && f->face_pid > 0) {
				log_info("DISCONNECT: face pid=%d scheduled cleanup in 3s", f->face_pid);
				f->kill_deadline = time(NULL) + 20;
			}
		}

		sm_run(&surf->sm, SURFACE_EV_APP_QUIT);
		surface_free(surf);
	}

	session_free(s);
	return 0;
}

/* --- CLOSE_SURFACE handler (app requests surface close) --- */

int facaded_handle_close_surface(facaded_t *m, int handle,
                                  uint16_t surface_id) {
	if (!m) return -1;

	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) return 0;

	facade_surface_t *surf = surface_find_by_session(s, surface_id);
	if (!surf) {
		log_warn("CLOSE_SURFACE: no surface %u in session %u", surface_id, s->id);
		return 0;
	}

	log_info("CLOSE_SURFACE: session %u closing surface %u (face_idx=%d, face_pid=%d, ref_count=%d)",
	         s->id, surface_id, surf->face_idx,
	         (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count) ?
	             m->faces[surf->face_idx].face_pid : -1,
	         (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count) ?
	             m->faces[surf->face_idx].ref_count : -1);

	/* Forward to face */
	if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count) {
		facade_face_t *f = &m->faces[surf->face_idx];
		if (f->face_pid > 0) {
			msg_buf_t msg = msg_begin(CMD_CLOSE, 0, (uint8_t)surf->id);
			msg_send(m->face_srv, f->face_handle, &msg);
		}

		if (f->ref_count > 0) f->ref_count--;

		if (f->ref_count == 0 && f->face_pid > 0) {
			log_info("CLOSE_SURFACE: face pid=%d scheduled cleanup in 3s", f->face_pid);
			f->kill_deadline = time(NULL) + 20;
		}
	}

	surface_free(surf);
	return 0;
}

/* --- SEND_BLUEPRINT handler (stub) --- */

int facaded_handle_send_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len) {
	(void)m; (void)handle; (void)payload; (void)len;
	log_warn("SEND_BLUEPRINT: not yet implemented");
	return 0;
}

/* --- USE_BLUEPRINT handler (stub) --- */

int facaded_handle_use_blueprint(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len) {
	(void)m; (void)handle; (void)payload; (void)len;
	log_warn("USE_BLUEPRINT: not yet implemented");
	return 0;
}
