/* admin_cmd.c */
/* CMD_* write handlers — admin sessions only */

#include "admin.h"
#include "../internal.h"
#include "../i18n/i18n.h"
#include "../i18n/import.h"
#include "../../log.h"
#include "../../sha256.h"
#include <stdlib.h>
#include <string.h>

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
static int handle_set_style(facaded_t *m, int handle,
                            const uint8_t *payload, uint16_t len);
static int handle_set_i18n(facaded_t *m, int handle,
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
	return facade_broker_client_is_admin((const facade_broker_t *)m, handle);
}

/* --- Send CMD_ACK --- */

static void send_ack(facaded_t *m, int handle, int ok, const char *msg) {
	msg_buf_t reply = msg_begin(CMD_STATE_ACK, 0, 0);
	msg_append_u8(&reply, ok ? 1 : 0);
	msg_append_str(&reply, msg);
	admin_send(m, handle, &reply);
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
/* payload: pref_key (app_name | app_identity | face_type), lang.
 * After write, re-emits matching live surfaces so i18n_translate_tree
 * picks up the new target — same UX as SET_I18N. No app-side reload. */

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
	if (rc != 0) {
		free((char *)face); free((char *)lang);
		send_ack(m, handle, 0, "failed to set language");
		return -1;
	}

	/* Re-emit every surface whose translate pass would read this pref:
	 * bp_pref_get keys are app_name, then app_identity, then face_type. */
	int reloaded = 0;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		int match = (s->app_name && strcmp(s->app_name, face) == 0) ||
		            (s->app_identity && strcmp(s->app_identity, face) == 0);
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (!surf->face_type) continue;
			if (!match && strcmp(surf->face_type, face) != 0)
				continue;
			if (facade_broker_reload_surface((facade_broker_t *)m,
			                                 s->id, surf->id) == 0)
				reloaded++;
		}
	}

	log_info("CMD_SET_LANGUAGE: '%s'='%s' → %d surfaces reloaded",
	         face, lang, reloaded);
	free((char *)face); free((char *)lang);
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

		/* my_very_own rows load under the app's active language.
		 * store_pref_get returns 1=found (NOT 0-on-success). */
		char lang[64] = "en";
		if (store_pref_get(m->store, identity, "language",
		                   lang, sizeof(lang)) <= 0 || !lang[0])
			snprintf(lang, sizeof(lang), "en");

		int n = i18n_import_app_sources(m->store, bp_dir, identity,
		                                global_i18n, lang);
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

/* --- CMD_SET_STYLE --- */
/* payload: face_id, app_identity, stylesheet_path
 * empty app_identity = global style for this face */

static int handle_set_style(facaded_t *m, int handle,
                            const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *face_id = read_str(payload, len, &off);
	const char *app_identity = read_str(payload, len, &off);
	const char *path = read_str(payload, len, &off);

	if (!face_id || !path) {
		free((char *)face_id); free((char *)app_identity); free((char *)path);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	/* Empty identity stores NULL → global fallback via store_style_get */
	int rc = store_style_set(m->store, face_id,
	                         (app_identity && app_identity[0]) ? app_identity : NULL,
	                         path);

	/* Hot-reload: push new style to live matching surfaces (no full
	 * blueprint re-emit — face applies via CMD_CONFIG / on_config). */
	if (rc == 0)
		facade_broker_style_push((facade_broker_t *)m, face_id,
		                          app_identity);

	free((char *)face_id); free((char *)app_identity); free((char *)path);

	if (rc != 0) {
		send_ack(m, handle, 0, "failed to set style");
		return -1;
	}

	log_info("CMD_SET_STYLE: OK");
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SET_I18N --- */
/* Layer 4 personal override (override_level=3).
 * payload: app_identity, lang, key, value
 * empty app_identity = global scope; empty value = clear override.
 * After write, re-emits matching surfaces so the new string shows
 * without a separate Reload Blueprint (same UX as SET_STYLE push). */

static int handle_set_i18n(facaded_t *m, int handle,
                           const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *app_identity = read_str(payload, len, &off);
	const char *lang = read_str(payload, len, &off);
	const char *key = read_str(payload, len, &off);
	const char *value = read_str(payload, len, &off);

	if (!lang || !lang[0] || !key || !key[0] || !value) {
		free((char *)app_identity); free((char *)lang);
		free((char *)key); free((char *)value);
		send_ack(m, handle, 0, "missing arguments");
		return -1;
	}

	const char *id = (app_identity && app_identity[0]) ? app_identity : NULL;
	int cleared = !value[0];
	int rc = cleared
		? store_i18n_clear_override(m->store, key, lang, id)
		: store_i18n_set_override(m->store, key, lang, value, id);

	if (rc != 0) {
		free((char *)app_identity); free((char *)lang);
		free((char *)key); free((char *)value);
		send_ack(m, handle, 0, "failed to set i18n override");
		return -1;
	}

	/* Auto-reload: re-emit live surfaces so i18n_translate_tree picks
	 * up the new winner. Global override → all; per-app → that app. */
	int reloaded = 0;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		if (id && s->app_identity && strcmp(s->app_identity, id) != 0)
			continue;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (!surf->face_type) continue;
			if (facade_broker_reload_surface((facade_broker_t *)m,
			                                 s->id, surf->id) == 0)
				reloaded++;
		}
	}

	log_info("CMD_SET_I18N: %s '%s'='%s' scope=%s → %d surfaces reloaded",
	         cleared ? "cleared" : "set", key, cleared ? "" : value,
	         id ? id : "global", reloaded);
	free((char *)app_identity); free((char *)lang);
	free((char *)key); free((char *)value);
	send_ack(m, handle, 1, "ok");
	return 0;
}

/* --- CMD_SWITCH_FACE --- */
/* payload: face_type, app_filter — empty filter = global swap */

static int handle_switch_face(facaded_t *m, int handle,
                                const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *face_type = read_str(payload, len, &off);

	if (!face_type) {
		send_ack(m, handle, 0, "missing face type");
		return -1;
	}

	const char *app_filter = read_str(payload, len, &off);
	if (app_filter && !app_filter[0]) {
		free((char *)app_filter);
		app_filter = NULL;
	}

	int rc = facade_broker_switch_face((facade_broker_t *)m, face_type,
	                                   app_filter);
	free((char *)face_type);
	free((char *)app_filter);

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

		if (app_filter && s->app_identity &&
		    strcmp(s->app_identity, app_filter) != 0)
			continue;

		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			if (!surf->face_type) continue;

			log_info("RELOAD: session %u surface %u app='%s' → REPLACING",
			         s->id, surf->id, s->app_name);
			if (facade_broker_reload_surface((facade_broker_t *)m,
			                                 s->id, surf->id) == 0)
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
	/* Topology A: (session, surface) pair. [u16 session][u8 surface] */
	if (len < 3) {
		send_ack(m, handle, 0, "missing session_id+surface_id");
		return -1;
	}

	uint32_t session_id = unpack_u16(payload);
	uint32_t surface_id = payload[2];

	log_info("ADMIN_CLOSE_SURFACE: s%u/%u", session_id, surface_id);

	/* Teardown + app-visible FACE_CRASHED live in the host-support API. */
	if (facade_broker_close_surface((facade_broker_t *)m, session_id, surface_id,
	                                REASON_ADMIN_CLOSE) != 0) {
		send_ack(m, handle, 0, "surface not found");
		return -1;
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
	[CMD_SET_STYLE]          = handle_set_style,
	[CMD_SET_I18N]          = handle_set_i18n,
	[CMD_SWITCH_FACE]      = handle_switch_face,
	[CMD_RELOAD_BLUEPRINT]   = handle_reload_blueprint,
	[CMD_ADMIN_CLOSE_SURFACE] = handle_close_surface,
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
