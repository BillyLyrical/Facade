/* admin_cmd.c */
/* CMD_* write handlers — admin sessions only */

#include "admin.h"
#include "../internal.h"
#include "../session/session.h"
#include "../lifecycle/teardown.h"
#include "../i18n/i18n.h"
#include "../i18n/import.h"
#include "../../log.h"
#include "../../sha256.h"
#include <stdlib.h>
#include <string.h>
#include <signal.h>

/* --- Forward declarations for admin handlers --- */

static int handle_add_blueprint(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len);
static int handle_remove_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len);
static int handle_save_blueprint(facaded_t *m, int handle,
                                 const uint8_t *payload, uint16_t len);
static int handle_add_face(facaded_t *m, int handle,
                             const uint8_t *payload, uint16_t len);
static int handle_remove_face(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len);
static int handle_set_default_face(facaded_t *m, int handle,
                                     const uint8_t *payload, uint16_t len);
static int handle_set_pref(facaded_t *m, int handle,
                           const uint8_t *payload, uint16_t len);
static int handle_register_logic(facaded_t *m, int handle,
                                 const uint8_t *payload, uint16_t len);
static int handle_remove_logic(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len);
static int handle_add_translation(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len);
static int handle_set_language(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len);
static int handle_clear_cache(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len);
static int handle_import_i18n(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len);
static int handle_set_font(facaded_t *m, int handle,
                           const uint8_t *payload, uint16_t len);
static int handle_switch_face(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len);
static int handle_reload_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len);
static int handle_close_surface(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len);

/* --- Admin check --- */

static int is_admin(facaded_t *m, int handle) {
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle == handle &&
		    m->sessions[i].app_handle != 0)
			return m->sessions[i].is_admin;
	}
	return 0;
}

/* --- Send CMD_ACK --- */

static void send_ack(facaded_t *m, int handle, int ok, const char *msg) {
	msg_buf_t reply = msg_begin(CMD_STATE_ACK, 0, 0);
	msg_append_u8(&reply, ok ? 1 : 0);
	msg_append_str(&reply, msg);
	msg_send(m->bind_srv, handle, &reply);
}

/* --- CMD_ADD_BLUEPRINT --- */

static int handle_add_blueprint(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *logic = read_str(payload, len, &off);
	const char *name = read_str(payload, len, &off);
	const char *path = read_str(payload, len, &off);

	if (!logic || !name || !path) {
		free((char *)logic); free((char *)name); free((char *)path);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	/* Compute checksum of the file at path */
	char *checksum = sha256_file(path);

	int rc = store_blueprint_add(m->store, logic, name, path, checksum, NULL);
	free((char *)logic); free((char *)name); free((char *)path);
	free(checksum);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to add blueprint");
		return -1;
	}

	log_info("CMD_ADD_BLUEPRINT: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_REMOVE_BLUEPRINT --- */

static int handle_remove_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *logic = read_str(payload, len, &off);
	const char *name = read_str(payload, len, &off);

	if (!logic || !name) {
		free((char *)logic); free((char *)name);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_blueprint_remove(m->store, logic, name);
	free((char *)logic); free((char *)name);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to remove blueprint");
		return -1;
	}

	log_info("CMD_REMOVE_BLUEPRINT: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SAVE_BLUEPRINT --- */

static int handle_save_blueprint(facaded_t *m, int handle,
                                 const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *logic = read_str(payload, len, &off);
	const char *name = read_str(payload, len, &off);
	const char *text = read_str(payload, len, &off);

	if (!logic || !name || !text) {
		free((char *)logic); free((char *)name); free((char *)text);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_blueprint_save(m->store, logic, name, text,
	                              m->config ? m->config->blueprint_dir : NULL,
	                              NULL);
	free((char *)logic); free((char *)name); free((char *)text);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to save blueprint");
		return -1;
	}

	log_info("CMD_SAVE_BLUEPRINT: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_ADD_FACE --- */

static int handle_add_face(facaded_t *m, int handle,
                             const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *id = read_str(payload, len, &off);
	const char *path = read_str(payload, len, &off);
	const char *name = read_str(payload, len, &off);

	if (!id || !path) {
		free((char *)id); free((char *)path); free((char *)name);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_face_add(m->store, id, path, name ? name : "", 0);
	free((char *)id); free((char *)path); free((char *)name);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to add face");
		return -1;
	}

	log_info("CMD_ADD_FACE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_REMOVE_FACE --- */

static int handle_remove_face(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *id = read_str(payload, len, &off);

	if (!id) {
		send_ack(m, handle, 0, "missing face id");
		return -1;
	}

	int rc = store_face_remove(m->store, id);
	free((char *)id);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to remove face");
		return -1;
	}

	log_info("CMD_REMOVE_FACE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SET_DEFAULT_FACE --- */

static int handle_set_default_face(facaded_t *m, int handle,
                                     const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *id = read_str(payload, len, &off);

	if (!id) {
		send_ack(m, handle, 0, "missing face id");
		return -1;
	}

	int rc = store_face_set_default(m->store, id);
	free((char *)id);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to set default face");
		return -1;
	}

	log_info("CMD_SET_DEFAULT_FACE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SET_PREF --- */

static int handle_set_pref(facaded_t *m, int handle,
                           const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *face = read_str(payload, len, &off);
	const char *key = read_str(payload, len, &off);
	const char *val = read_str(payload, len, &off);

	if (!face || !key || !val) {
		free((char *)face); free((char *)key); free((char *)val);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_pref_set(m->store, face, key, val);
	free((char *)face); free((char *)key); free((char *)val);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to set pref");
		return -1;
	}

	log_info("CMD_SET_PREF: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_REGISTER_LOGIC --- */

static int handle_register_logic(facaded_t *m, int handle,
                                 const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *logic = read_str(payload, len, &off);
	const char *bp = read_str(payload, len, &off);
	const char *face = read_str(payload, len, &off);

	if (off + 1 > len) { free((char *)logic); free((char *)bp); free((char *)face); return -1; }
	uint8_t auto_launch = payload[off];

	if (!logic || !bp || !face) {
		free((char *)logic); free((char *)bp); free((char *)face);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_logic_register(m->store, logic, bp, NULL, face, auto_launch);
	free((char *)logic); free((char *)bp); free((char *)face);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to register logic");
		return -1;
	}

	log_info("CMD_REGISTER_LOGIC: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_REMOVE_LOGIC --- */

static int handle_remove_logic(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *logic = read_str(payload, len, &off);

	if (!logic) {
		send_ack(m, handle, 0, "missing logic name");
		return -1;
	}

	int rc = store_logic_remove(m->store, logic);
	free((char *)logic);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to remove logic");
		return -1;
	}

	log_info("CMD_REMOVE_LOGIC: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_ADD_TRANSLATION --- */

static int handle_add_translation(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *src_lang = read_str(payload, len, &off);
	const char *dst_lang = read_str(payload, len, &off);
	const char *src = read_str(payload, len, &off);
	const char *dst = read_str(payload, len, &off);

	if (!src_lang || !dst_lang || !src || !dst) {
		free((char *)src_lang); free((char *)dst_lang);
		free((char *)src); free((char *)dst);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_translation_add(m->store, src_lang, dst_lang, src, dst);
	free((char *)src_lang); free((char *)dst_lang);
	free((char *)src); free((char *)dst);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to add translation");
		return -1;
	}

	log_info("CMD_ADD_TRANSLATION: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SET_LANGUAGE --- */

static int handle_set_language(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *face = read_str(payload, len, &off);
	const char *lang = read_str(payload, len, &off);

	if (!face || !lang) {
		free((char *)face); free((char *)lang);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_pref_set(m->store, face, "language", lang);
	free((char *)face); free((char *)lang);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to set language");
		return -1;
	}

	log_info("CMD_SET_LANGUAGE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_CLEAR_CACHE --- */

static int handle_clear_cache(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *identity = read_str(payload, len, &off);

	/* NULL identity = clear all apps */
	int rc = store_cache_clear(m->store, identity);
	free((char *)identity);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to clear cache");
		return -1;
	}

	log_info("CMD_CLEAR_CACHE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_IMPORT_I18N --- */

static int handle_import_i18n(facaded_t *m, int handle,
                              const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *identity = read_str(payload, len, &off);

	/* NULL identity = import for all apps */
	const char *bp_dir = m->config ? m->config->blueprint_dir : NULL;

	if (identity) {
		/* Import for specific app */
		char global_i18n[1024] = {0};
		if (bp_dir) {
			/* Derive global i18n dir from blueprint_dir */
			snprintf(global_i18n, sizeof(global_i18n), "%s/../i18n", bp_dir);
		}

		int n = i18n_import_app_sources(m->store, bp_dir, identity, global_i18n);
		free((char *)identity);

		if (n < 0) {
			send_ack(m, handle, 0, "failed to import i18n");
			return -1;
		}

		char msg[128];
		snprintf(msg, sizeof(msg), "imported %d entries", n);
		log_info("CMD_IMPORT_I18N: OK (%s)", msg);
		send_ack(m, handle, 1, msg);
	} else {
		/* TODO: import for all registered apps */
		free((char *)identity);
		send_ack(m, handle, 0, "import for all apps not yet implemented");
		return -1;
	}

	return 0;
}

/* --- CMD_SET_FONT --- */

static int handle_set_font(facaded_t *m, int handle,
                           const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *type = read_str(payload, len, &off);
	const char *font_path = read_str(payload, len, &off);
	const char *font_name = read_str(payload, len, &off);

	if (!type || !font_path) {
		free((char *)type); free((char *)font_path); free((char *)font_name);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	int rc = store_font_set(m->store, NULL, NULL, NULL, type, font_path,
	                        font_name ? font_name : "");
	free((char *)type); free((char *)font_path); free((char *)font_name);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to set font");
		return -1;
	}

	log_info("CMD_SET_FONT: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SWITCH_FACE --- */

static int handle_switch_face(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *face_type = read_str(payload, len, &off);

	if (!face_type) {
		send_ack(m, handle, 0, "missing face type");
		return -1;
	}

	int rc = session_switch_face(m, face_type);
	free((char *)face_type);

	if (rc != 0) {
		send_ack(m, handle, 0, "no sessions to switch");
		return -1;
	}

	log_info("CMD_SWITCH_FACE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_RELOAD_BLUEPRINT --- */

static int handle_reload_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len) {
	/* Optional: app_identity filter. Empty/null = reload all surfaces */
	uint16_t off = 0;
	const char *app_filter = read_str(payload, len, &off);
	if (app_filter && app_filter[0] == '\0') {
		free((char *)app_filter);
		app_filter = NULL;
	}

	int reloaded = 0;

	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (sm_state(&surf->sm) != SURFACE_RUNNING) continue;
			if (!surf->face_type) continue;

			if (app_filter && s->app_identity &&
			    strcmp(s->app_identity, app_filter) != 0)
				continue;

			facade_face_t *f = face_find(m, surf->face_type);
			if (!f) continue;

			log_info("RELOAD: session %u surface %u app='%s' → REPLACING",
			         s->id, surf->id, s->app_name);
			surf->replace_reason = REASON_HOT_RELOAD;
			free(surf->switch_face_type);
			surf->switch_face_type = NULL; /* same face */
			sm_run(&surf->sm, SURFACE_EV_REPLACE);
			reloaded++;
		}
	}

	free((char *)app_filter);

	log_info("CMD_RELOAD_BLUEPRINT: %d surfaces reloaded", reloaded);
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_CLOSE_SURFACE --- */

static int handle_close_surface(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len) {
	if (len < 2) {
		send_ack(m, handle, 0, "missing surface_id");
		return -1;
	}

	uint16_t surface_id = unpack_u16(payload);
	facade_surface_t *surf = surface_find_by_id(m, surface_id);
	if (!surf) {
		send_ack(m, handle, 0, "surface not found");
		return -1;
	}

	/* Find parent session */
	facade_session_t *s = NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (!m->sessions[i].surfaces) continue;
		for (uint32_t j = 0; j < m->sessions[i].surface_count; j++) {
			if (&m->sessions[i].surfaces[j] == surf) {
				s = &m->sessions[i];
				break;
			}
		}
		if (s) break;
	}

	log_info("ADMIN_CLOSE_SURFACE: session %u surface %u", s ? s->id : 0, surface_id);

	/* Unified teardown (Phase 1). App still gets FACE_CRASHED on admin
	 * close — replaced by reasons in Phase 3+ app-visible messages. */
	surf->close_reason = REASON_ADMIN_CLOSE;
	lifecycle_surface_teardown(m, s, surf, TEARDOWN_ADMIN_CLOSE);

	/* Preserve existing app-visible behaviour for admin close. */
	if (s) {
		msg_buf_t msg = msg_begin(CMD_FACE_CRASHED, 0, 0);
		msg_send(m->bind_srv, s->app_handle, &msg);
	}

	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- Dispatch --- */

int admin_state_handle(facaded_t *m, int handle, uint8_t cmd,
                       const uint8_t *payload, uint16_t len);

/* Admin sub-command handler type */
typedef int (*admin_handler_t)(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len);

/* Declare exposed vars (wrapper for different flag values) */
static int handle_declare_exposed(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len) {
	return facaded_handle_declare_vars(m, handle, payload, len, 1);
}

static int handle_declare_accepted(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len) {
	return facaded_handle_declare_vars(m, handle, payload, len, 0);
}

/* Admin command jump table */
static admin_handler_t admin_handlers[CMD_COUNT] = {
	[CMD_ADD_BLUEPRINT]      = handle_add_blueprint,
	[CMD_REMOVE_BLUEPRINT]   = handle_remove_blueprint,
	[CMD_SAVE_BLUEPRINT]     = handle_save_blueprint,
	[CMD_ADD_FACE]         = handle_add_face,
	[CMD_REMOVE_FACE]      = handle_remove_face,
	[CMD_SET_DEFAULT_FACE] = handle_set_default_face,
	[CMD_SET_PREF]           = handle_set_pref,
	[CMD_REGISTER_LOGIC]     = handle_register_logic,
	[CMD_REMOVE_LOGIC]       = handle_remove_logic,
	[CMD_ADD_TRANSLATION]    = handle_add_translation,
	[CMD_SET_LANGUAGE]       = handle_set_language,
	[CMD_CLEAR_CACHE]        = handle_clear_cache,
	[CMD_IMPORT_I18N]        = handle_import_i18n,
	[CMD_SET_FONT]           = handle_set_font,
	[CMD_SWITCH_FACE]      = handle_switch_face,
	[CMD_RELOAD_BLUEPRINT]   = handle_reload_blueprint,
	[CMD_ADMIN_CLOSE_SURFACE] = handle_close_surface,
	[CMD_DECLARE_EXPOSED]    = handle_declare_exposed,
	[CMD_DECLARE_ACCEPTED]   = handle_declare_accepted,
};

int admin_handle(facaded_t *m, int handle, uint8_t cmd,
                 const uint8_t *payload, uint16_t len) {
	/* CMD_RELOAD_BLUEPRINT is app-or-admin (V4 plan). An app reloads
	 * its own surfaces via the app_identity filter; admin may pass empty
	 * to reload everything. Every other write stays admin-only. */
	if (cmd != CMD_RELOAD_BLUEPRINT && !is_admin(m, handle)) {
		log_warn("ADMIN: rejected cmd %d from non-admin client %d", cmd, handle);
		send_ack(m, handle, 0, "not admin");
		return -1;
	}

	/* Route to state handlers for CMD_STATE_* commands */
	if (cmd >= CMD_STATE_ACK && cmd <= CMD_STATE_VARS) {
		return admin_state_handle(m, handle, cmd, payload, len);
	}

	if (cmd >= CMD_COUNT || !admin_handlers[cmd]) {
		log_warn("ADMIN: unknown cmd %d", cmd);
		return -1;
	}
	return admin_handlers[cmd](m, handle, payload, len);
}
