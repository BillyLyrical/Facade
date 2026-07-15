/* bind_admin.c */
/* Admin command wrappers — all CMD_* functions */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Admin command send helper --- */

static int send_admin_cmd(masque_bind_t *b, uint8_t type, uint8_t sub,
                          const void *extra, uint16_t extra_len) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(type, sub, 0, 0, 0, 0, 0, extra, extra_len, &msg_len);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

/* --- CMD_ADD_BLUEPRINT --- */

int masque_bind_cmd_add_blueprint(masque_bind_t *b, const char *logic,
                                   const char *name, const char *path) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, path) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_ADD_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REMOVE_BLUEPRINT --- */

int masque_bind_cmd_remove_blueprint(masque_bind_t *b, const char *logic,
                                      const char *name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_REMOVE_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SAVE_BLUEPRINT --- */

int masque_bind_cmd_save_blueprint(masque_bind_t *b, const char *logic,
                                    const char *name, const char *text) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, text) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_SAVE_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_ADD_FACADE --- */

int masque_bind_cmd_add_facade(masque_bind_t *b, const char *id,
                                const char *path, const char *name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, id) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, path) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_ADD_FACADE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REMOVE_FACADE --- */

int masque_bind_cmd_remove_facade(masque_bind_t *b, const char *id) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, id) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_REMOVE_FACADE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_DEFAULT_FACADE --- */

int masque_bind_cmd_set_default_facade(masque_bind_t *b, const char *id) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, id) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_SET_DEFAULT_FACADE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_PREF --- */

int masque_bind_cmd_set_pref(masque_bind_t *b, const char *facade,
                              const char *key, const char *val) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, key) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, val) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_SET_PREF, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REGISTER_LOGIC --- */

int masque_bind_cmd_register_logic(masque_bind_t *b, const char *logic,
                                    const char *bp, const char *facade,
                                    int auto_launch) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, bp) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_u8(&extra, &len, auto_launch ? 1 : 0) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_REGISTER_LOGIC, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_REMOVE_LOGIC --- */

int masque_bind_cmd_remove_logic(masque_bind_t *b, const char *logic) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_REMOVE_LOGIC, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_ADD_TRANSLATION --- */

int masque_bind_cmd_add_translation(masque_bind_t *b, const char *src_lang,
                                     const char *dst_lang, const char *src,
                                     const char *dst) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, src_lang) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, dst_lang) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, src) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, dst) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_ADD_TRANSLATION, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_LANGUAGE --- */

int masque_bind_cmd_set_language(masque_bind_t *b, const char *facade,
                                  const char *lang) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, lang) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_SET_LANGUAGE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_CLEAR_CACHE --- */

int masque_bind_cmd_clear_cache(masque_bind_t *b, const char *identity) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, identity) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_CLEAR_CACHE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_IMPORT_I18N --- */

int masque_bind_cmd_import_i18n(masque_bind_t *b, const char *identity) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, identity) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_IMPORT_I18N, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SWITCH_FACADE --- */

int masque_bind_cmd_switch_facade(masque_bind_t *b, const char *facade_type) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, facade_type) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_SWITCH_FACADE, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_RELOAD_BLUEPRINT --- */

int masque_bind_cmd_reload_blueprint(masque_bind_t *b, const char *app_filter) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	/* app_filter can be NULL to reload all */
	if (bind_append_str(&extra, &len, app_filter ? app_filter : "") < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_RELOAD_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

/* --- CMD_SET_FONT --- */

int masque_bind_cmd_set_font(masque_bind_t *b, const char *type,
                             const char *font_path, const char *font_name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, type) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, font_path) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_str(&extra, &len, font_name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_ADMIN, SUB_SET_FONT, extra, len);
	free(extra);
	return rc;
}

/* --- Query commands --- */

int masque_bind_cmd_query_fonts(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_FONTS, NULL, 0);
}

int masque_bind_cmd_query_blueprints(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_BLUEPRINTS, NULL, 0);
}

int masque_bind_cmd_query_facades(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_FACADES, NULL, 0);
}

int masque_bind_cmd_query_logics(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_LOGICS, NULL, 0);
}

int masque_bind_cmd_query_prefs(masque_bind_t *b, const char *facade) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, CMD_STATE, SUB_STATE_PREFS, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_query_languages(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_LANGUAGES, NULL, 0);
}

int masque_bind_cmd_query_translations(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_TRANSLATIONS, NULL, 0);
}

int masque_bind_cmd_refresh(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_REFRESH, NULL, 0);
}

/* --- CMD_CLOSE_SURFACE --- */

int masque_bind_cmd_close_surface(masque_bind_t *b, uint16_t surface_id) {
	uint8_t extra[2];
	bind_pack_u16(extra, surface_id);
	return send_admin_cmd(b, CMD_ADMIN, SUB_ADMIN_CLOSE_SURFACE, extra, 2);
}

/* --- STATE_SESSIONS --- */

int masque_bind_cmd_query_sessions(masque_bind_t *b) {
	return send_admin_cmd(b, CMD_STATE, SUB_STATE_SESSIONS, NULL, 0);
}
