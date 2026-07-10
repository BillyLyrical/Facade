/* session.c */
/* Session lifecycle: create, track, destroy */

#include "masqued.h"
#include "internal.h"
#include "spawn.h"
#include "../log.h"
#include "../masqued/parse/parser.h"
#include "i18n/i18n.h"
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
	free(s->bp_name);
	free(s->bp_text);
	free(s->bp_path);
	free(s->facade_pref);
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

	/* Validate admin */
	if (s->is_admin && m->config) {
		if (!config_admin_allowed(m->config, s->app_name)) {
			log_warn("HELLO: admin rejected for '%s'", s->app_name);
			s->is_admin = 0;
		}
	}

	s->state = SESSION_WAITING_FACE;
	log_info("HELLO: session %u app='%s' admin=%d", s->id, s->app_name, s->is_admin);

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

	/* Facade preference (optional) */
	if (off < len) {
		const char *facade = read_str(payload, len, &off);
		if (facade && facade[0]) {
			s->facade_pref = strdup(facade);
			log_debug("REGISTER: session %u facade='%s'", s->id, facade);
		}
		free((char *)facade);
	}

	s->state = SESSION_WAITING_FACE;
	log_debug("REGISTER: session %u blueprint='%s' facade='%s'",
	          s->id, s->bp_name ? s->bp_name : "(text)",
	          s->facade_pref ? s->facade_pref : "(default)");

	/* Spawn FACE if not already running for this type */
	const char *face_type = s->facade_pref ? s->facade_pref : "default";
	if (!face_find(m, face_type)) {
		if (masque_spawn_face(m, s) < 0) {
			log_error("REGISTER: failed to spawn FACE for '%s'", face_type);
			msg_buf_t err = msg_begin(MSG_ERROR, 0);
			msg_append_str(&err, "failed to spawn facade");
			msg_send(m->bind_srv, handle, &err);
			return -1;
		}
	} else {
		log_debug("REGISTER: reusing existing FACE '%s'", face_type);
		/* TODO: send NEW_SURFACE to existing FACE */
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

	log_info("DISCONNECT: session %u app='%s' (crash or ungraceful exit)", s->id, s->app_name);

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

	log_info("FACE_DISCONNECT: face='%s' pid=%d (crash or exit)", f->face_type, f->face_pid);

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

	/* Find or create face entry */
	masque_face_t *f = NULL;
	if (s->facade_pref) {
		f = face_find(m, s->facade_pref);
	}
	if (!f) {
		f = face_alloc(m);
		f->face_type = strdup(s->facade_pref ? s->facade_pref : "default");
	}
	f->face_handle = handle;
	f->face_uri = strdup(uri);
	f->ref_count++;

	s->face_idx = (uint32_t)(f - m->faces);

	log_info("FACE_HELLO: session %u face='%s' uri='%s' pid=%d",
	         s->id, f->face_type, uri, f->face_pid);

	/* --- Blueprint pipeline --- */

	/* Resolve blueprint text */
	const char *bp_text = s->bp_text;
	char *bp_from_db = NULL;

	if (!bp_text && s->bp_name) {
		/* Look up in DB */
		bp_from_db = malloc(4096);
		if (bp_from_db) {
			if (store_blueprint_get(m->store, s->app_name, s->bp_name,
			                        bp_from_db, 4096) == 0) {
				/* bp_from_db is now the path — read the file */
				/* TODO: read file contents */
				log_debug("BLUEPRINT: resolved '%s' from DB", s->bp_name);
			} else {
				free(bp_from_db);
				bp_from_db = NULL;
			}
		}
	}

	if (!bp_text && !bp_from_db) {
		log_error("BLUEPRINT: no blueprint for session %u", s->id);
		/* Send ERROR to app */
		msg_buf_t err = msg_begin(MSG_ERROR, 0);
		msg_append_str(&err, "no blueprint configured");
		msg_send(m->bind_srv, s->app_handle, &err);
		return -1;
	}

	/* Parse */
	const char *parse_err = NULL;
	int parse_line = 0, parse_col = 0;
	MasqueTree *tree = masque_parse(bp_text ? bp_text : bp_from_db,
	                                &parse_err, &parse_line, &parse_col);
	free(bp_from_db);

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

	/* i18n translate */
	masque_i18n_t *i18n = i18n_create(m->store);
	if (i18n) {
		/* Set target language from user prefs */
		char lang[16] = {0};
		if (f->face_type) {
			store_pref_get(m->store, f->face_type, "language", lang, sizeof(lang));
		}
		if (lang[0]) {
			i18n_set_target_lang(i18n, lang);
		}
		i18n_translate_tree(i18n, tree);
		i18n_free(i18n);
	}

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

	/* Build masque-kv stylesheet from config */
	int has_style = 0;
	uint8_t style_dialect = STYLE_DIALECT_NONE;
	char *style_text = NULL;
	uint32_t style_len = 0;

	if (m->config && m->config->font_path && m->config->font_path[0]) {
		char buf[512];
		snprintf(buf, sizeof(buf), "font = %s\nfont_size = %d\n",
		         m->config->font_path, m->config->font_size);
		style_text = strdup(buf);
		style_len = (uint32_t)strlen(style_text);
		style_dialect = STYLE_DIALECT_MASQUE_KV;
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
	/* Append raw widget tree bytes */
	uint8_t *tmp = realloc(msg.data, msg.len + stream.size);
	if (tmp) {
		memcpy(tmp + msg.len, stream.bytes, stream.size);
		msg.data = tmp;
		msg.len += stream.size;
	}
	masque_stream_free(stream);
	free(style_text);

	log_info("BLUEPRINT: session %u surface %u tree %u bytes style=%s",
	         s->id, s->surface_id, stream.size,
	         has_style ? "masque-kv" : "none");

	return msg_send(m->face_srv, f->face_handle, &msg);
}

/* --- FACE_READY handler --- */

int masqued_handle_face_ready(masqued_t *m, int handle,
                              const uint8_t *payload, uint16_t len) {
	(void)handle;
	if (!m || !payload || len < 2) return -1;

	uint16_t off = 0;
	if (off + 2 > len) return -1;
	uint16_t surface_id = unpack_u16(payload + off);
	off += 2;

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

	/* Send OK_SURFACE to app */
	msg_buf_t msg = msg_begin(MSG_OK_SURFACE, surface_id);
	msg_append_str(&msg, f->face_uri);
	return msg_send(m->bind_srv, s->app_handle, &msg);
}
