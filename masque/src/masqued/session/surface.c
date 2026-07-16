/* surface.c */
/* Blueprint pipeline: resolve → parse → validate → i18n → emit → NEW_SURFACE */

#include "../masqued.h"
#include "../internal.h"
#include "../blueprint/blueprint.h"
#include "../../log.h"
#include "../parse/parser.h"
#include "../i18n/i18n.h"
#include "session.h"
#include <stdlib.h>
#include <string.h>

int resolve_and_send_surface(masqued_t *m, masque_surface_t *surf,
                             masque_face_t *f) {
	if (!m || !surf || !f) return -1;

	/* Find parent session for app_identity */
	const char *app_identity = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			if (&s->surfaces[j] == surf) {
				app_identity = s->app_identity;
				break;
			}
		}
		if (app_identity) break;
	}

	const char *bp_dir = m->config ? m->config->blueprint_dir : NULL;
	char *bp_resolved = bp_resolve(m->store, bp_dir,
	                               app_identity, surf->bp_name, surf->bp_text);

	if (!bp_resolved) {
		log_error("BLUEPRINT: no blueprint for surface %u", surf->id);
		msg_buf_t err = msg_begin(CMD_OK, SUB_ERROR, 0, 0, 0, 0, 0);
		msg_append_str(&err, "no blueprint configured");
		msg_send(m->bind_srv, 0, &err);
		return -1;
	}

	const char *parse_err = NULL;
	int parse_line = 0, parse_col = 0;
	MasqueTree *tree = masque_parse(bp_resolved,
	                                &parse_err, &parse_line, &parse_col);
	free(bp_resolved);

	if (!tree) {
		log_error("PARSE: %s at %d:%d", parse_err ? parse_err : "unknown",
		          parse_line, parse_col);
		msg_buf_t err = msg_begin(CMD_OK, SUB_ERROR, 0, 0, 0, 0, 0);
		msg_append_str(&err, parse_err ? parse_err : "parse error");
		msg_send(m->bind_srv, 0, &err);
		return -1;
	}

	/* Pass 2: expand macros */
	const char *expand_err = NULL;
	int expand_line = 0, expand_col = 0;
	MasqueTree *expanded = masque_expand_macros(tree, &expand_err,
	                                            &expand_line, &expand_col);
	if (!expanded) {
		log_error("EXPAND: %s at %d:%d", expand_err ? expand_err : "unknown",
		          expand_line, expand_col);
		msg_buf_t err = msg_begin(CMD_OK, SUB_ERROR, 0, 0, 0, 0, 0);
		msg_append_str(&err, expand_err ? expand_err : "macro expansion error");
		msg_send(m->bind_srv, 0, &err);
		masque_tree_free(tree);
		return -1;
	}
	tree = expanded;

	MasqueErrorList errors = masque_validate(tree);
	if (errors.count > 0) {
		log_error("VALIDATE: %u errors, first at %d:%d", errors.count,
		          errors.errors[0].line, errors.errors[0].col);
		msg_buf_t err = msg_begin(CMD_OK, SUB_ERROR, 0, 0, 0, 0, 0);
		msg_append_str(&err, errors.errors[0].msg);
		msg_send(m->bind_srv, 0, &err);
		masque_error_free(errors);
		masque_tree_free(tree);
		return -1;
	}
	masque_error_free(errors);

	masque_i18n_t *i18n = i18n_create(m->store);
	if (i18n) {
		const char *lang = bp_pref_get(bp_dir, app_identity,
		                               m->store, f->face_type, "language");
		if (lang && lang[0])
			i18n_set_target_lang(i18n, lang);
		i18n_set_app_identity(i18n, app_identity);
	}
	i18n_translate_tree(i18n, tree);
	if (i18n) i18n_free(i18n);

	MasqueStream stream = masque_emit(tree);
	masque_tree_free(tree);

	if (!stream.bytes || stream.size == 0) {
		log_error("EMIT: empty stream");
		msg_buf_t err = msg_begin(CMD_OK, SUB_ERROR, 0, 0, 0, 0, 0);
		msg_append_str(&err, "emit failed");
		msg_send(m->bind_srv, 0, &err);
		return -1;
	}

	int has_style = 0;
	uint8_t style_dialect = STYLE_DIALECT_NONE;
	char *style_text = NULL;
	uint32_t style_len = 0;

	const char *global_style = (m->config && m->config->facade_style &&
	                            m->config->facade_style[0]) ? m->config->facade_style : NULL;

	style_text = bp_resolve_stylesheet(m->store, app_identity,
	                                    f->face_type,
	                                    f->style_dialects, f->style_dialect_count,
	                                    global_style, &style_dialect);

	if (style_text && style_text[0]) {
		style_len = (uint32_t)strlen(style_text);
		has_style = 1;
	}

	msg_buf_t msg = msg_begin(CMD_SURFACE, SUB_NEW_SURFACE, 0, (int16_t)surf->id, 0, 0, 0);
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

	log_info("BLUEPRINT: surface %u tree %u bytes style=%s",
	         surf->id, tree_size,
	         has_style ? "masque-kv" : "none");

	log_info("BLUEPRINT: msg total %u bytes (header=16 has_style=%u style_len=%u tree_len=%u)",
	         msg.len, has_style, style_len, tree_size);

	/* Hex dump first 16 bytes of tree data in message */
	if (stream.bytes && stream.size >= 16) {
		const uint8_t *t = (const uint8_t *)msg.data + msg.len - stream.size;
		log_info("BLUEPRINT: tree data [0..15]: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
		         t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7],
		         t[8], t[9], t[10], t[11], t[12], t[13], t[14], t[15]);
	}

	return msg_send(m->face_srv, f->face_handle, &msg);
}
