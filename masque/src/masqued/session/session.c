/* session.c */
/* Session lifecycle: create, track, destroy */

#include "../masqued.h"
#include "../internal.h"
#include "../spawn.h"
#include "../blueprint/blueprint.h"
#include "../../log.h"
#include "../parse/parser.h"
#include "../i18n/i18n.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

/* --- Session management --- */

masque_session_t *session_alloc(masqued_t *m) {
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

/* --- Forward declarations --- */
static int resolve_and_send_surface(masqued_t *m, masque_session_t *s,
                                    masque_face_t *f);

/* --- HELLO handler --- */

int masqued_handle_hello(masqued_t *m, int handle,
                         const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;

	/* name */
	const char *name = read_str(payload, len, &off);
	if (!name) {
		log_warn("HELLO: missing app name");
		return -1;
	}

	/* flags */
	if (off + 1 > len) { free((char *)name); return -1; }
	uint8_t flags = payload[off];

	/* Check if already registered */
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].state != SESSION_DEAD) {
			log_warn("HELLO: client %d already registered", handle);
			free((char *)name);
			return -1;
		}
	}

	/* Create session */
	masque_session_t *s = session_alloc(m);
	if (!s) { free((char *)name); return -1; }

	s->app_handle = handle;
	s->app_name = (char *)name;
	s->is_admin = (flags & HELLO_FLAG_ADMIN) ? 1 : 0;

	/* Get peer PID and compute identity for anti-spoofing */
	int pid = 0;
	if (ipc_server_get_peer_pid(m->bind_srv, handle, &pid) == 0 && pid > 0) {
		s->app_pid = pid;
		s->app_identity = bp_compute_identity(s->app_name, pid);
	}
	if (!s->app_identity) {
		/* Fallback: use app name only (less secure, but functional) */
		s->app_identity = strdup(s->app_name);
		log_warn("HELLO: no PID for session %u, using name-only identity '%s'",
		         s->id, s->app_identity);
	}

	/* Validate admin */
	if (s->is_admin && m->config) {
		if (!config_admin_allowed(m->config, s->app_name)) {
			log_warn("HELLO: admin rejected for '%s'", s->app_name);
			s->is_admin = 0;
		}
	}

	s->state = SESSION_WAITING_FACE;
	log_info("HELLO: session %u app='%s' identity='%s' admin=%d pid=%d",
	         s->id, s->app_name, s->app_identity, s->is_admin, s->app_pid);

	/* Send OK_GET_READY */
	msg_buf_t msg = msg_begin(MSG_OK_GET_READY, 0);
	msg_append_u32(&msg, s->id);
	return msg_send(m->bind_srv, handle, &msg);
}

/* --- REGISTER handler --- */

int masqued_handle_register(masqued_t *m, int handle,
                            const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	/* Find session by handle */
	masque_session_t *s = session_find_by_handle(m, handle);
	if (!s) {
		log_warn("REGISTER: no session for client %d", handle);
		return -1;
	}

	uint16_t off = 0;

	/* Blueprint name or text */
	const char *bp = read_str(payload, len, &off);
	if (bp) {
		/* Heuristic: if it looks like a path or has newlines, it's text */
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

	/* Determine facade: check logic_registrations for this app, else default */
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
		/* Reuse existing FACE — wire up session and send NEW_SURFACE */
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
	if (!s) return 0; /* already dead or unknown */

	log_info("QUIT: session %u app='%s'", s->id, s->app_name);

	/* Send CLOSE_SURFACE to FACE before cleanup */
	if (s->face_idx != UINT32_MAX && s->face_idx < m->face_count) {
		masque_face_t *f = &m->faces[s->face_idx];
		if (f->face_pid > 0 && s->surface_id > 0) {
			msg_buf_t msg = msg_begin(MSG_CLOSE_SURFACE, s->surface_id);
			msg_send(m->face_srv, f->face_handle, &msg);
			log_debug("QUIT: sent CLOSE_SURFACE %u to FACE pid=%d", s->surface_id, f->face_pid);
		}

		/* Decrement FACE ref count */
		if (f->ref_count > 0) f->ref_count--;

		/* If last user, kill FACE */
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
	if (!s) return 0; /* already dead or unknown */

	log_info("DISCONNECT: session %u app='%s' (exit or ungraceful disconnect)", s->id, s->app_name);

	/* Send CLOSE_SURFACE to FACE if surface was created */
	if (s->face_idx != UINT32_MAX && s->face_idx < m->face_count) {
		masque_face_t *f = &m->faces[s->face_idx];
		if (f->face_pid > 0 && s->surface_id > 0) {
			msg_buf_t msg = msg_begin(MSG_CLOSE_SURFACE, s->surface_id);
			msg_send(m->face_srv, f->face_handle, &msg);
			log_debug("DISCONNECT: sent CLOSE_SURFACE %u to FACE pid=%d", s->surface_id, f->face_pid);
		}

		/* Decrement FACE ref count */
		if (f->ref_count > 0) f->ref_count--;

		/* If last user, kill FACE */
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

/* --- FACE disconnect handler (FACE crash) --- */

int masqued_handle_face_disconnect(masqued_t *m, int handle) {
	if (!m) return -1;

	/* Find the FACE entry by handle */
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

	/* Notify all sessions using this FACE */
	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		if (s->state != SESSION_DEAD && s->face_idx != UINT32_MAX &&
		    &m->faces[s->face_idx] == f) {
			log_info("FACE_DISCONNECT: notifying session %u app='%s'", s->id, s->app_name);
			msg_buf_t msg = msg_begin(MSG_FACE_CRASHED, 0);
			msg_send(m->bind_srv, s->app_handle, &msg);
			s->state = SESSION_DEAD;
		}
	}

	/* Clean up FACE entry */
	free(f->face_type);
	free(f->face_uri);
	memset(f, 0, sizeof(*f));

	return 0;
}

/* --- Blueprint pipeline + NEW_SURFACE --- */

static int resolve_and_send_surface(masqued_t *m, masque_session_t *s,
                                    masque_face_t *f) {
	/* Resolve blueprint text via pipeline: inline → DB pin → filesystem */
	const char *bp_dir = m->config ? m->config->blueprint_dir : NULL;
	char *bp_resolved = bp_resolve(m->store, bp_dir,
	                               s->app_identity, s->bp_name, s->bp_text);

	if (!bp_resolved) {
		log_error("BLUEPRINT: no blueprint for session %u", s->id);
		msg_buf_t err = msg_begin(MSG_ERROR, 0);
		msg_append_str(&err, "no blueprint configured");
		msg_send(m->bind_srv, s->app_handle, &err);
		return -1;
	}

	/* Parse */
	const char *parse_err = NULL;
	int parse_line = 0, parse_col = 0;
	MasqueTree *tree = masque_parse(bp_resolved,
	                                &parse_err, &parse_line, &parse_col);
	free(bp_resolved);

	if (!tree) {
		log_error("PARSE: %s at %d:%d", parse_err ? parse_err : "unknown",
		          parse_line, parse_col);
		msg_buf_t err = msg_begin(MSG_ERROR, 0);
		msg_append_str(&err, parse_err ? parse_err : "parse error");
		msg_send(m->bind_srv, s->app_handle, &err);
		return -1;
	}

	/* Validate */
	MasqueErrorList errors = masque_validate(tree);
	if (errors.count > 0) {
		log_error("VALIDATE: %u errors, first at %d:%d", errors.count,
		          errors.errors[0].line, errors.errors[0].col);
		msg_buf_t err = msg_begin(MSG_ERROR, 0);
		msg_append_str(&err, errors.errors[0].msg);
		msg_send(m->bind_srv, s->app_handle, &err);
		masque_error_free(errors);
		masque_tree_free(tree);
		return -1;
	}
	masque_error_free(errors);

	/* i18n translate — always run to resolve Blueprint Translate blocks */
	masque_i18n_t *i18n = i18n_create(m->store);
	if (i18n) {
		const char *lang = bp_pref_get(bp_dir, s->app_identity,
		                               m->store, f->face_type, "language");
		if (lang && lang[0]) {
			i18n_set_target_lang(i18n, lang);
		}
		i18n_set_app_identity(i18n, s->app_identity);
	}
	i18n_translate_tree(i18n, tree);
	if (i18n) i18n_free(i18n);

	/* Emit */
	MasqueStream stream = masque_emit(tree);
	masque_tree_free(tree);

	if (!stream.bytes || stream.size == 0) {
		log_error("EMIT: empty stream");
		msg_buf_t err = msg_begin(MSG_ERROR, 0);
		msg_append_str(&err, "emit failed");
		msg_send(m->bind_srv, s->app_handle, &err);
		return -1;
	}

	/* Assign surface ID */
	s->surface_id = m->next_surface_id++;

	/* Resolve stylesheet: DB style_prefs → global masque-kv fallback */
	int has_style = 0;
	uint8_t style_dialect = STYLE_DIALECT_NONE;
	char *style_text = NULL;
	uint32_t style_len = 0;

	const char *global_style = (m->config && m->config->facade_style &&
	                            m->config->facade_style[0]) ? m->config->facade_style : NULL;

	style_text = bp_resolve_stylesheet(m->store, s->app_identity,
	                                    f->face_type,
	                                    f->style_dialects, f->style_dialect_count,
	                                    global_style, &style_dialect);

	if (style_text && style_text[0]) {
		style_len = (uint32_t)strlen(style_text);
		has_style = 1;
	}

	/* Send NEW_SURFACE to FACE */
	msg_buf_t msg = msg_begin(MSG_NEW_SURFACE, s->surface_id);
	msg_append_u8(&msg, has_style ? 1 : 0);
	if (has_style) {
		msg_append_u8(&msg, style_dialect);
		msg_append_u32(&msg, style_len);
		uint8_t *tmp = realloc(msg.data, msg.len + style_len);
		if (tmp) {
			memcpy(tmp + msg.len, style_text, style_len);
			msg.data = tmp;
			msg.len += style_len;
		}
	}
	msg_append_u32(&msg, stream.size);
	uint8_t *tmp = realloc(msg.data, msg.len + stream.size);
	if (tmp) {
		memcpy(tmp + msg.len, stream.bytes, stream.size);
		msg.data = tmp;
		msg.len += stream.size;
	}
	uint32_t tree_size = stream.size;
	masque_stream_free(stream);
	free(style_text);

	log_info("BLUEPRINT: session %u surface %u tree %u bytes style=%s",
	         s->id, s->surface_id, tree_size,
	         has_style ? "masque-kv" : "none");

	return msg_send(m->face_srv, f->face_handle, &msg);
}

/* --- FACE_HELLO handler --- */

int masqued_handle_face_hello(masqued_t *m, int handle,
                              const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;

	/* session_id */
	if (off + 4 > len) return -1;
	uint32_t session_id = unpack_u32(payload + off);
	off += 4;

	/* URI */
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

	/* Store FACE info */
	s->face_handle = handle;
	s->state = SESSION_WAITING_READY;

	/* Find or create face entry using the session's facade type */
	const char *face_type = s->face_type ? s->face_type : m->default_facade;
	masque_face_t *f = face_find(m, face_type);
	if (!f) {
		f = face_alloc(m);
		f->face_type = strdup(face_type ? face_type : "default");
	}
	f->face_handle = handle;
	f->face_uri = strdup(uri);
	f->ref_count++;

	/* Parse style dialect priorities (optional, after URI) */
	if (off + 1 <= len) {
		f->style_dialect_count = payload[off++];
		if (f->style_dialect_count > 4) f->style_dialect_count = 4;
		for (uint8_t i = 0; i < f->style_dialect_count && off < len; i++)
			f->style_dialects[i] = payload[off++];
		log_debug("FACE_HELLO: session %u face dialects [%d,%d,%d,%d] count=%d",
		          s->id, f->style_dialects[0], f->style_dialects[1],
		          f->style_dialects[2], f->style_dialects[3], f->style_dialect_count);
	}

	/* PSK auth check (optional, after dialects) */
	if (m->config && m->config->quic_psk && m->config->quic_psk[0]) {
		const char *client_psk = read_str(payload, len, &off);
		if (!client_psk || strcmp(client_psk, m->config->quic_psk) != 0) {
			log_warn("FACE_HELLO: session %u PSK auth failed", s->id);
			free((char *)client_psk);
			free((char *)uri);
			/* Clean up face entry */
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

	/* --- Blueprint pipeline --- */
	return resolve_and_send_surface(m, s, f);
}

/* --- FACE_READY handler --- */

int masqued_handle_face_ready(masqued_t *m, int handle,
                              uint16_t surface_id) {
	(void)handle;

	/* Find session by surface_id */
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

	/* Find FACE URI */
	if (s->face_idx >= m->face_count) return -1;
	masque_face_t *f = &m->faces[s->face_idx];
	if (!f->face_uri) return -1;

	/* If this is a facade swap, send MSG_RECONNECT instead of OK_SURFACE */
	if (s->switch_face_type) {
		log_info("FACE_READY: session %u swapping to '%s', sending MSG_RECONNECT uri='%s'",
		         s->id, s->switch_face_type, f->face_uri);
		msg_buf_t msg = msg_begin(MSG_RECONNECT, 0);
		msg_append_str(&msg, f->face_uri);
		free(s->switch_face_type);
		s->switch_face_type = NULL;
		return msg_send(m->bind_srv, s->app_handle, &msg);
	}

	/* Normal: send OK_SURFACE to app */
	msg_buf_t msg = msg_begin(MSG_OK_SURFACE, surface_id);
	msg_append_str(&msg, f->face_uri);
	return msg_send(m->bind_srv, s->app_handle, &msg);
}

/* --- Facade swap (hot reload) --- */

int session_switch_facade(masqued_t *m, const char *new_face_type) {
	if (!m || !new_face_type) return -1;

	int swapped = 0;

	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		if (s->state != SESSION_RUNNING) continue;
		if (!s->face_type) continue;
		if (strcmp(s->face_type, new_face_type) == 0) continue; /* already there */

		log_info("SWITCH: session %u app='%s' from '%s' to '%s'",
		         s->id, s->app_name, s->face_type, new_face_type);

		/* Mark swap in progress */
		free(s->switch_face_type);
		s->switch_face_type = strdup(new_face_type);

		/* Find or spawn the new facade */
		masque_face_t *f = face_find(m, new_face_type);
		if (!f) {
			/* Need to spawn. Temporarily set face_type for spawn. */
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
			/* Restore old type — the new face will set face_idx when it
			 * connects via FACE_HELLO. */
			free(s->face_type);
			s->face_type = old_type;
		} else {
			/* New facade already running — reuse it.
			 * Set face_idx so FACE_HELLO handler wires us up. */
			s->face_idx = (uint32_t)(f - m->faces);
			s->face_handle = f->face_handle;
			f->ref_count++;
			/* Re-send blueprint to new facade */
			resolve_and_send_surface(m, s, f);
		}

		/* Decrement old facade ref count */
		if (s->face_idx != UINT32_MAX && s->face_idx < m->face_count) {
			masque_face_t *old = &m->faces[s->face_idx];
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
