/* surface.c */
/* Blueprint pipeline: resolve → parse → validate → i18n → emit → NEW_SURFACE */

#include "../facaded.h"
#include "../internal.h"
#include "../../log.h"
#include "../parse/parser.h"
#include "session.h"
#include <stdlib.h>
#include <string.h>

int resolve_and_send_surface(facaded_t *m, facade_surface_t *surf,
                             facade_face_t *f) {
	if (!m || !surf || !f) return -1;

	/* Find parent session for app_identity */
	const char *app_identity = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			if (&s->surfaces[j] == surf) {
				app_identity = s->app_identity;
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
		m->ops.apply_i18n(m->ops.ud, app_identity, f->face_type, tree);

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

	if (m->ops.resolve_stylesheet) {
		style_text = m->ops.resolve_stylesheet(m->ops.ud, app_identity,
		                                       f->face_type,
		                                       f->style_dialects,
		                                       f->style_dialect_count,
		                                       &style_dialect);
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
	         has_style ? "facade-kv" : "none");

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
