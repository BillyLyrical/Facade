/* bind_admin.c */
/* Admin command wrappers — all CMD_* functions */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Admin command send helper --- */

static int send_admin_cmd(facade_bind_t *b, uint8_t cmd,
                          const void *extra, uint16_t extra_len) {
	if (!b || !b->conn) return FACADE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(cmd, 0, 0, extra, extra_len, &msg_len);
	if (!msg) return FACADE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : FACADE_BIND_ERR_SEND;
}

/* --- CMD_ADD_BLUEPRINT --- */

int facade_bind_cmd_add_blueprint(facade_bind_t *b, const char *logic,
                                   const char *name, const char *path) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, path) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADD_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REMOVE_BLUEPRINT --- */

int facade_bind_cmd_remove_blueprint(facade_bind_t *b, const char *logic,
                                      const char *name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_REMOVE_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SAVE_BLUEPRINT --- */

int facade_bind_cmd_save_blueprint(facade_bind_t *b, const char *logic,
                                    const char *name, const char *text) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, text) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SAVE_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_ADD_FACE --- */

int facade_bind_cmd_add_face(facade_bind_t *b, const char *id,
                                const char *path, const char *name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, id) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, path) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADD_FACE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REMOVE_FACE --- */

int facade_bind_cmd_remove_face(facade_bind_t *b, const char *id) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, id) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_REMOVE_FACE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_DEFAULT_FACE --- */

int facade_bind_cmd_set_default_face(facade_bind_t *b, const char *id) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, id) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_DEFAULT_FACE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_PREF --- */

int facade_bind_cmd_set_pref(facade_bind_t *b, const char *face,
                              const char *key, const char *val) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, face) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, key) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, val) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_PREF, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REGISTER_LOGIC --- */

int facade_bind_cmd_register_logic(facade_bind_t *b, const char *logic,
                                    const char *bp, const char *face,
                                    int auto_launch) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, bp) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, face) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_u8(&extra, &len, auto_launch ? 1 : 0) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_REGISTER_LOGIC, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REMOVE_LOGIC --- */

int facade_bind_cmd_remove_logic(facade_bind_t *b, const char *logic) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_REMOVE_LOGIC, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_ADD_TRANSLATION --- */

int facade_bind_cmd_add_translation(facade_bind_t *b, const char *src_lang,
                                     const char *dst_lang, const char *src,
                                     const char *dst) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, src_lang) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, dst_lang) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, src) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, dst) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADD_TRANSLATION, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_LANGUAGE --- */

int facade_bind_cmd_set_language(facade_bind_t *b, const char *face,
                                  const char *lang) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, face) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, lang) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_LANGUAGE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_CLEAR_CACHE --- */

int facade_bind_cmd_clear_cache(facade_bind_t *b, const char *identity) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, identity) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_CLEAR_CACHE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_IMPORT_I18N --- */

int facade_bind_cmd_import_i18n(facade_bind_t *b, const char *identity) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, identity) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_IMPORT_I18N, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SWITCH_FACE --- */

int facade_bind_cmd_switch_face(facade_bind_t *b, const char *face_type,
                                const char *app_filter) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, face_type) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, app_filter ? app_filter : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SWITCH_FACE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_RELOAD_BLUEPRINT --- */

int facade_bind_cmd_reload_blueprint(facade_bind_t *b, const char *app_filter) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, app_filter ? app_filter : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_RELOAD_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_FONT --- */

int facade_bind_cmd_set_font(facade_bind_t *b, const char *type,
                             const char *font_path, const char *font_name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, type) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, font_path) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, font_name) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_FONT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_NETWORK --- */

int facade_bind_cmd_set_network(facade_bind_t *b, const char *key,
                                const char *value) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, key) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, value) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_NETWORK, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_LOG --- */

int facade_bind_cmd_set_log(facade_bind_t *b, const char *target,
                            int level, int rollover, int retention) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, target ? target : "") < 0) {
		free(extra); return FACADE_BIND_ERR_NOMEM;
	}
	if (bind_append_u8(&extra, &len, (uint8_t)level) < 0 ||
	    bind_append_u8(&extra, &len, rollover ? 1 : 0) < 0) {
		free(extra); return FACADE_BIND_ERR_NOMEM;
	}
	/* retention is u16 LE after the two u8s */
	uint8_t keep[2] = {
		(uint8_t)(retention & 0xFF),
		(uint8_t)((retention >> 8) & 0xFF)
	};
	if (bind_append_u8(&extra, &len, keep[0]) < 0 ||
	    bind_append_u8(&extra, &len, keep[1]) < 0) {
		free(extra); return FACADE_BIND_ERR_NOMEM;
	}
	int rc = send_admin_cmd(b, CMD_SET_LOG, extra, len);
	free(extra);
	return rc;
}

int facade_bind_cmd_query_log(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_LOG, NULL, 0);
}

/* --- CMD_SET_STYLE --- */

int facade_bind_cmd_set_style(facade_bind_t *b, const char *face_id,
                              const char *app_identity, const char *path) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, face_id) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, app_identity ? app_identity : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, path) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_STYLE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_I18N (Layer 4 personal override) --- */

int facade_bind_cmd_set_i18n(facade_bind_t *b, const char *app_identity,
                             const char *lang, const char *key,
                             const char *value) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, app_identity ? app_identity : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, lang ? lang : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, key ? key : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, value ? value : "") < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_SET_I18N, extra, len);
	free(extra);
	return rc;
}

/* --- Query commands --- */

int facade_bind_cmd_query_fonts(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_FONTS, NULL, 0);
}

int facade_bind_cmd_query_network(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_NETWORK, NULL, 0);
}

int facade_bind_cmd_query_blueprints(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_BLUEPRINTS, NULL, 0);
}

int facade_bind_cmd_query_faces(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_FACES, NULL, 0);
}

int facade_bind_cmd_query_logics(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_LOGICS, NULL, 0);
}

int facade_bind_cmd_query_prefs(facade_bind_t *b, const char *face) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, face) < 0) { free(extra); return FACADE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_STATE_PREFS, extra, len);
	free(extra);
	return rc;
}

int facade_bind_cmd_query_languages(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_LANGUAGES, NULL, 0);
}

int facade_bind_cmd_query_translations(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_TRANSLATIONS, NULL, 0);
}

int facade_bind_cmd_refresh(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_REFRESH, NULL, 0);
}

/* --- CMD_CLOSE_SURFACE --- */

int facade_bind_cmd_close_surface(facade_bind_t *b, uint16_t surface_id) {
	uint8_t extra[2];
	bind_pack_u16(extra, surface_id);
	return send_admin_cmd(b, CMD_ADMIN_CLOSE_SURFACE, extra, 2);
}

/* --- STATE_SESSIONS --- */

int facade_bind_cmd_query_sessions(facade_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE_SESSIONS, NULL, 0);
}
