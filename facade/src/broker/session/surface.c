/* surface.c */
/* Blueprint pipeline: resolve → parse → validate → i18n → emit → NEW_SURFACE
 * + stylesheet hot-reload (mtime watch → CMD_CONFIG). */

#include "../facaded.h"
#include "../internal.h"
#include "../peer.h"
#include "../../log.h"
#include "../parse/parser.h"
#include "session.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int resolve_and_send_surface(facaded_t *m, facade_surface_t *surf,
                             facade_face_t *f) {
	if (!m || !surf || !f) return -1;

	/* Find parent session for app_name + app_identity */
	const char *app_identity = NULL;
	const char *app_name = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			if (&s->surfaces[j] == surf) {
				app_identity = s->app_identity;
				app_name = s->app_name;
				break;
			}
		}
		if (app_identity) break;
	}

	/* Blueprint: inline text wins; otherwise ask the host. Policy
	 * (store, filesystem, naming) lives behind resolve_blueprint. */
	char *bp_resolved = NULL;
	if (surf->bp_text && surf->bp_text[0]) {
		bp_resolved = strdup(surf->bp_text);
	} else if (m->ops.resolve_blueprint) {
		if (m->ops.resolve_blueprint(m->ops.ud, app_identity,
		                            surf->bp_name, &bp_resolved) != 0)
			bp_resolved = NULL;
	}

	if (!bp_resolved) {
		log_error("BLUEPRINT: no blueprint for surface %u", surf->id);
		msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
		msg_append_str(&err, "no blueprint configured");
		msg_send(m->bind_srv, 0, &err);
		return -1;
	}

	const char *parse_err = NULL;
	int parse_line = 0, parse_col = 0;
	FacadeTree *tree = facade_parse(bp_resolved, app_identity,
	                                &parse_err, &parse_line, &parse_col);
	free(bp_resolved);

	if (!tree) {
		log_error("PARSE: %s at %d:%d", parse_err ? parse_err : "unknown",
		          parse_line, parse_col);
		msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
		msg_append_str(&err, parse_err ? parse_err : "parse error");
		msg_send(m->bind_srv, 0, &err);
		return -1;
	}

	/* Pass 2: expand macros */
	const char *expand_err = NULL;
	int expand_line = 0, expand_col = 0;
	FacadeTree *expanded = facade_expand_macros(tree, &expand_err,
	                                            &expand_line, &expand_col);
	if (!expanded) {
		log_error("EXPAND: %s at %d:%d", expand_err ? expand_err : "unknown",
		          expand_line, expand_col);
		msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
		msg_append_str(&err, expand_err ? expand_err : "macro expansion error");
		msg_send(m->bind_srv, 0, &err);
		facade_tree_free(tree);
		return -1;
	}
	tree = expanded;

	FacadeErrorList errors = facade_validate(tree);
	if (errors.count > 0) {
		log_error("VALIDATE: %u errors, first at %d:%d", errors.count,
		          errors.errors[0].line, errors.errors[0].col);
		msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
		msg_append_str(&err, errors.errors[0].msg);
		msg_send(m->bind_srv, 0, &err);
		facade_error_free(errors);
		facade_tree_free(tree);
		return -1;
	}
	facade_error_free(errors);

	/* i18n data is policy; the tree walk is the host's to apply. */
	if (m->ops.apply_i18n)
		m->ops.apply_i18n(m->ops.ud, app_name, app_identity,
		                  f->face_type, tree);

	/* Topology: one window = one surface. Multi-window REGISTER fans out
	 * N surfaces; each emits only its top-level Window/Dialog. */
	if (surf->window_index != UINT32_MAX) {
		facade_tree_isolate_window(tree, surf->window_index);
		log_debug("BLUEPRINT: surface %u isolated window %u",
		          surf->id, surf->window_index);
	}

	FacadeStream stream = facade_emit(tree);
	facade_tree_free(tree);

	if (!stream.bytes || stream.size == 0) {
		log_error("EMIT: empty stream");
		msg_buf_t err = msg_begin(CMD_ERROR, 0, 0);
		msg_append_str(&err, "emit failed");
		msg_send(m->bind_srv, 0, &err);
		return -1;
	}

	int has_style = 0;
	uint8_t style_dialect = STYLE_DIALECT_NONE;
	char *style_text = NULL;
	uint32_t style_len = 0;
	char style_path[1024] = {0};

	if (m->ops.resolve_stylesheet) {
		style_text = m->ops.resolve_stylesheet(m->ops.ud, app_identity,
		                                       f->face_type,
		                                       f->style_dialects,
		                                       f->style_dialect_count,
		                                       &style_dialect,
		                                       style_path,
		                                       sizeof(style_path));
	}

	/* Remember file path for mtime hot-reload; empty = nothing to watch. */
	free(surf->style_path);
	surf->style_path = NULL;
	surf->style_mtime = 0;
	surf->style_dialect = STYLE_DIALECT_NONE;
	if (style_path[0]) {
		surf->style_path = strdup(style_path);
		surf->style_dialect = style_dialect;
		struct stat st;
		if (stat(style_path, &st) == 0)
			surf->style_mtime = st.st_mtime;
	}

	if (style_text && style_text[0]) {
		style_len = (uint32_t)strlen(style_text);
		has_style = 1;
	}

	/* Topology A: window is (session, surface) on the wire. */
	msg_buf_t msg = msg_begin(CMD_NEW_SURFACE,
	                           (uint16_t)(surf->session ? surf->session->id : 0),
	                           (uint8_t)surf->id);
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
	facade_stream_free(stream);
	free(style_text);

	log_info("BLUEPRINT: surface %u tree %u bytes style=%s",
	         surf->id, tree_size,
	         has_style ? "yes" : "none");

	/* N2: remote face — ship tree over peer instead of local FACE socket. */
	if (surf->session && surf->session->peer_role == 1) {
		int rc = peer_send_tree(m, surf->session, msg.data, msg.len);
		free(msg.data);
		msg.data = NULL;
		return rc;
	}

	/* Multi-viewer: same tree to OBSERVE handles, then the seat.
	 * msg_send frees — fan-out must clone first. */
	surface_observer_fanout(m, surf, &msg);
	return msg_send(m->face_srv, f->face_handle, &msg);
}

/* Snapshot tree to one FACE handle (OBSERVE attach) without re-emitting
 * to the seat or other observers. Stack face redirects the send target;
 * observer list is masked so fan-out does not double-deliver. */
int surface_send_tree_to(facaded_t *m, facade_surface_t *surf,
                         facade_face_t *f, int handle) {
	if (!m || !surf || !f || handle < 0) return -1;

	facade_face_t tmp = *f;
	tmp.face_handle = handle;

	uint8_t saved = surf->observer_count;
	surf->observer_count = 0;
	int rc = resolve_and_send_surface(m, surf, &tmp);
	surf->observer_count = saved;
	return rc;
}

/* --- Stylesheet hot-reload (Phase 7) --- */

/* Read entire file into malloc'd NUL-terminated buffer; NULL on failure. */
static char *style_read_file(const char *path, uint32_t *len_out) {
	FILE *f = fopen(path, "r");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long fsize = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fsize <= 0) {
		fclose(f);
		return NULL;
	}
	char *text = malloc(fsize + 1);
	if (!text) {
		fclose(f);
		return NULL;
	}
	size_t n = fread(text, 1, fsize, f);
	text[n] = '\0';
	fclose(f);
	if (len_out) *len_out = (uint32_t)n;
	return text;
}

/* CMD_CONFIG payload: [dialect:u8][content_len:u32][content bytes] */
int surface_send_style_config(facaded_t *m, facade_surface_t *surf,
                              facade_face_t *f) {
	if (!m || !surf || !f || !surf->style_path || !m->face_srv) return -1;
	if (f->face_handle < 0) return -1;

	uint32_t len = 0;
	char *text = style_read_file(surf->style_path, &len);
	if (!text || len == 0) {
		free(text);
		return -1;
	}

	msg_buf_t msg = msg_begin(CMD_CONFIG,
	                          (uint16_t)(surf->session ? surf->session->id : 0),
	                          (uint8_t)surf->id);
	msg_append_u8(&msg, surf->style_dialect);
	msg_append_u32(&msg, len);
	uint8_t *tmp = realloc(msg.data, msg.len + len);
	if (tmp) {
		memcpy(tmp + msg.len, text, len);
		msg.data = tmp;
		msg.len += len;
	}
	free(text);

	log_info("STYLE_HOT: surface %u reload %s (%u bytes, dialect=%u)",
	         surf->id, surf->style_path, len, surf->style_dialect);

	surface_observer_fanout(m, surf, &msg);
	return msg_send(m->face_srv, f->face_handle, &msg);
}

/* Called from facaded_poll timers: re-send when style file mtime moves. */
void surface_style_watch(facaded_t *m, time_t now) {
	if (!m) return;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (!surf->style_path) continue;
			uint8_t st = sm_state(&surf->sm);
			if (st != SURFACE_RUNNING) continue;
			if (surf->face_idx == UINT32_MAX ||
			    surf->face_idx >= m->face_count)
				continue;

			struct stat sb;
			if (stat(surf->style_path, &sb) != 0) continue;
			if (sb.st_mtime <= surf->style_mtime) continue;

			facade_face_t *f = &m->faces[surf->face_idx];
			if (surface_send_style_config(m, surf, f) == 0)
				surf->style_mtime = sb.st_mtime;
		}
	}
	(void)now;
}

/* face_type may be id ("veneer") or path ("/…/veneer") — basename match. */
static int style_face_matches(const char *surface_face, const char *face_id) {
	if (!surface_face || !face_id) return 0;
	if (strcmp(surface_face, face_id) == 0) return 1;
	const char *a = strrchr(surface_face, '/');
	const char *b = strrchr(face_id, '/');
	a = a ? a + 1 : surface_face;
	b = b ? b + 1 : face_id;
	return strcmp(a, b) == 0;
}

/* CMD_SET_STYLE wrote style_prefs — re-resolve matching live surfaces
 * and push CMD_CONFIG so Apply takes effect without Reload Blueprint. */
void surface_style_push_matching(facaded_t *m, const char *face_id,
                                 const char *app_identity) {
	if (!m || !face_id) return;
	const char *id_filter = (app_identity && app_identity[0])
	                        ? app_identity : NULL;

	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		/* NULL filter = every session; else exact identity match. */
		if (id_filter && (!s->app_identity ||
		    strcmp(s->app_identity, id_filter) != 0))
			continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (!style_face_matches(surf->face_type, face_id))
				continue;
			uint8_t st = sm_state(&surf->sm);
			if (st != SURFACE_RUNNING) continue;
			if (surf->face_idx == UINT32_MAX ||
			    surf->face_idx >= m->face_count)
				continue;

			facade_face_t *f = &m->faces[surf->face_idx];
			/* Re-resolve picks up the new style_prefs row. */
			char path[1024] = {0};
			uint8_t dialect = STYLE_DIALECT_NONE;
			const char *sid = s->app_identity;
			char *text = m->ops.resolve_stylesheet
				? m->ops.resolve_stylesheet(m->ops.ud, sid,
				                            f->face_type,
				                            f->style_dialects,
				                            f->style_dialect_count,
				                            &dialect, path,
				                            sizeof(path))
				: NULL;
			if (!text) continue;

			free(surf->style_path);
			surf->style_path = path[0] ? strdup(path) : NULL;
			surf->style_dialect = dialect;
			surf->style_mtime = 0;
			if (surf->style_path) {
				struct stat sb;
				if (stat(surf->style_path, &sb) == 0)
					surf->style_mtime = sb.st_mtime;
			}
			free(text);

			if (surf->style_path)
				surface_send_style_config(m, surf, f);
		}
	}
}
