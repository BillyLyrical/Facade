/* admin_state.c */
/* STATE_* read handlers — admin queries the store, responds with lists */

#include "admin.h"
#include "../internal.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* --- STATE_BLUEPRINTS --- */

struct bp_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void bp_collect(const char *logic, const char *name,
                        const char *path, void *ud) {
	struct bp_resp *r = ud;
	msg_append_str(r->msg, logic ? logic : "");
	msg_append_str(r->msg, name ? name : "");
	msg_append_str(r->msg, path ? path : "");
	r->count++;
}

static void handle_state_blueprints(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_BLUEPRINTS, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct bp_resp resp = { .msg = &reply, .count = 0 };
	store_blueprint_foreach(m->store, bp_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_BLUEPRINTS: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- STATE_FACES --- */

struct face_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void face_collect(const char *id, const char *path,
                           const char *name, int is_default, void *ud) {
	struct face_resp *r = ud;
	msg_append_str(r->msg, id ? id : "");
	msg_append_str(r->msg, path ? path : "");
	msg_append_str(r->msg, name ? name : "");
	msg_append_u8(r->msg, is_default ? 1 : 0);
	r->count++;
}

static void handle_state_faces(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_FACES, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct face_resp resp = { .msg = &reply, .count = 0 };
	store_face_foreach(m->store, face_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_FACES: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- STATE_LOGICS --- */

struct logic_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void logic_collect(const char *logic, const char *bp,
                           const char *face, int auto_launch, void *ud) {
	struct logic_resp *r = ud;
	msg_append_str(r->msg, logic ? logic : "");
	msg_append_str(r->msg, bp ? bp : "");
	msg_append_str(r->msg, face ? face : "");
	msg_append_u8(r->msg, auto_launch ? 1 : 0);
	r->count++;
}

static void handle_state_logics(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_LOGICS, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct logic_resp resp = { .msg = &reply, .count = 0 };
	store_logic_foreach(m->store, logic_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_LOGICS: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- STATE_PREFS --- */

struct pref_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void pref_collect(const char *key, const char *val, void *ud) {
	struct pref_resp *r = ud;
	msg_append_str(r->msg, key ? key : "");
	msg_append_str(r->msg, val ? val : "");
	r->count++;
}

static void handle_state_prefs(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len) {
	uint16_t off = 0;
	const char *face = read_str(payload, len, &off);

	msg_buf_t reply = msg_begin(CMD_STATE_PREFS, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	if (face) {
		struct pref_resp resp = { .msg = &reply, .count = 0 };
		store_pref_foreach(m->store, face, pref_collect, &resp);
		*(uint16_t *)(reply.data + count_pos) = resp.count;
		log_db("STATE_PREFS face='%s': %u entries", face, resp.count);
	} else {
		log_db("STATE_PREFS: missing face arg");
	}

	free((char *)face);
	admin_send(m, handle, &reply);
}

/* --- STATE_REFRESH --- */

static void handle_state_refresh(facaded_t *m, int handle) {
	log_db("STATE_REFRESH: re-read config + merge net.* from DB");
	if (m->config) config_free(m->config);
	m->config = config_load(NULL);
	/* DB over file — otherwise a share edit is clobbered by the next refresh. */
	net_policy_apply(m);
	msg_buf_t reply = msg_begin(CMD_STATE_ACK, 0, 0);
	msg_append_u8(&reply, 1);
	msg_append_str(&reply, "ok");
	admin_send(m, handle, &reply);
}

/* --- STATE_LANGUAGES --- */

struct lang_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void lang_collect(const char *lang, void *ud) {
	struct lang_resp *r = ud;
	msg_append_str(r->msg, lang ? lang : "");
	r->count++;
}

static void handle_state_languages(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_LANGUAGES, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct lang_resp resp = { .msg = &reply, .count = 0 };
	store_language_foreach(m->store, lang_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_LANGUAGES: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- STATE_TRANSLATIONS --- */

struct trans_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void trans_collect(const char *src_lang, const char *dst_lang,
                          const char *src, const char *dst, void *ud) {
	struct trans_resp *r = ud;
	msg_append_str(r->msg, src_lang ? src_lang : "");
	msg_append_str(r->msg, dst_lang ? dst_lang : "");
	msg_append_str(r->msg, src ? src : "");
	msg_append_str(r->msg, dst ? dst : "");
	r->count++;
}

static void handle_state_translations(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_TRANSLATIONS, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct trans_resp resp = { .msg = &reply, .count = 0 };
	store_translation_foreach(m->store, trans_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_TRANSLATIONS: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- STATE_FONTS --- */

struct font_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void font_collect(const char *type, const char *font_path,
                          const char *font_name, void *ud) {
	struct font_resp *r = ud;
	msg_append_str(r->msg, type ? type : "");
	msg_append_str(r->msg, font_path ? font_path : "");
	msg_append_str(r->msg, font_name ? font_name : "");
	r->count++;
}

static void handle_state_fonts(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_FONTS, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct font_resp resp = { .msg = &reply, .count = 0 };
	store_font_foreach(m->store, font_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_FONTS: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- STATE_SESSIONS --- */

static void handle_state_sessions(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_SESSIONS, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	uint16_t count = 0;
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (!s->surfaces) continue;
		if (s->app_handle == 0) continue;

		msg_append_u32(&reply, s->id);
		msg_append_str(&reply, s->app_name ? s->app_name : "");
		msg_append_str(&reply, s->app_identity ? s->app_identity : "");
		msg_append_u8(&reply, s->is_admin ? 1 : 0);

		/* Count active surfaces */
		uint8_t active = 0;
		for (uint32_t j = 0; j < s->surface_count; j++) {
			if (s->surfaces[j].sm.current != SURFACE_DEAD)
				active++;
		}
		msg_append_u8(&reply, active);
		count++;
	}

	*(uint16_t *)(reply.data + count_pos) = count;
	log_db("STATE_SESSIONS: %u sessions", count);
	admin_send(m, handle, &reply);
}

/* --- STATE_NETWORK --- */
/* Effective view: value + hot + source. source 0=unset, 1=DB, 2=file.
 * net.psk_set is a file-backed hint only — the secret never leaves facaded. */

#define NET_SRC_UNSET 0
#define NET_SRC_DB    1
#define NET_SRC_FILE  2

static void net_emit(msg_buf_t *reply, const char *key, const char *val,
                     int hot, int source) {
	msg_append_str(reply, key);
	msg_append_str(reply, val);
	msg_append_u8(reply, hot ? 1 : 0);
	msg_append_u8(reply, (uint8_t)source);
}

/* Pick effective value + source for one policy key.
 * m->config already holds the post-merge value; source is which layer won. */
static void net_lookup(facaded_t *m, const char *key, const char *field_val,
                       char *out, int out_cap, int *source) {
	char dbval[1024];
	int found = store_config_get(m->store, key, dbval, sizeof(dbval));
	if (found > 0) {
		snprintf(out, out_cap, "%s", dbval);
		*source = NET_SRC_DB;
	} else if (field_val && field_val[0]) {
		snprintf(out, out_cap, "%s", field_val);
		*source = NET_SRC_FILE;
	} else {
		out[0] = '\0';
		*source = NET_SRC_UNSET;
	}
}

static void handle_state_network(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_NETWORK, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	char val[1024];
	int src = NET_SRC_UNSET;
	uint16_t count = 0;

	net_lookup(m, "net.share",
	           m->config ? m->config->share : NULL,
	           val, sizeof(val), &src);
	net_emit(&reply, "net.share", val, 1, src);
	count++;

	net_lookup(m, "net.peers",
	           m->config ? m->config->peers : NULL,
	           val, sizeof(val), &src);
	net_emit(&reply, "net.peers", val, 0, src);
	count++;

	net_lookup(m, "net.quic_listen",
	           m->config ? m->config->quic_listen : NULL,
	           val, sizeof(val), &src);
	net_emit(&reply, "net.quic_listen", val, 0, src);
	count++;

	/* psk_set: presence hint from file. Never the secret. */
	{
		int set = m->config && m->config->quic_psk && m->config->quic_psk[0];
		net_emit(&reply, "net.psk_set", set ? "1" : "0", 0, NET_SRC_FILE);
		count++;
	}

	*(uint16_t *)(reply.data + count_pos) = count;
	log_db("STATE_NETWORK: %u entries", count);
	admin_send(m, handle, &reply);
}

/* --- STATE_LOG --- */

struct log_resp {
	msg_buf_t *msg;
	uint16_t   count;
};

static void log_collect(const char *target, int level,
                        const char *rollover, int retention, void *ud) {
	struct log_resp *r = ud;
	msg_append_str(r->msg, target ? target : "");
	msg_append_u8(r->msg, (uint8_t)level);
	msg_append_u8(r->msg, (rollover && strcmp(rollover, "daily") == 0) ? 1 : 0);
	msg_append_u16(r->msg, (uint16_t)(retention > 65535 ? 65535 : retention));
	r->count++;
}

static void handle_state_log(facaded_t *m, int handle) {
	msg_buf_t reply = msg_begin(CMD_STATE_LOG, 0, 0);
	uint16_t count_pos = reply.len;
	msg_append_u16(&reply, 0);

	struct log_resp resp = { .msg = &reply, .count = 0 };
	store_log_policy_foreach(m->store, log_collect, &resp);

	*(uint16_t *)(reply.data + count_pos) = resp.count;
	log_db("STATE_LOG: %u entries", resp.count);
	admin_send(m, handle, &reply);
}

/* --- Dispatch --- */

/* State handler type (unified signature) */
typedef int (*state_handler_t)(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len);

/* Wrapper functions for handlers with different signatures */
static int wrap_blueprints(facaded_t *m, int handle,
                           const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_blueprints(m, handle);
	return 0;
}

static int wrap_faces(facaded_t *m, int handle,
                        const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_faces(m, handle);
	return 0;
}

static int wrap_logics(facaded_t *m, int handle,
                       const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_logics(m, handle);
	return 0;
}

static int wrap_prefs(facaded_t *m, int handle,
                      const uint8_t *payload, uint16_t len) {
	handle_state_prefs(m, handle, payload, len);
	return 0;
}

static int wrap_refresh(facaded_t *m, int handle,
                        const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_refresh(m, handle);
	return 0;
}

static int wrap_languages(facaded_t *m, int handle,
                          const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_languages(m, handle);
	return 0;
}

static int wrap_translations(facaded_t *m, int handle,
                             const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_translations(m, handle);
	return 0;
}

static int wrap_fonts(facaded_t *m, int handle,
                      const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_fonts(m, handle);
	return 0;
}

static int wrap_sessions(facaded_t *m, int handle,
                         const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_sessions(m, handle);
	return 0;
}

static int wrap_network(facaded_t *m, int handle,
                        const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_network(m, handle);
	return 0;
}

static int wrap_log(facaded_t *m, int handle,
                    const uint8_t *payload, uint16_t len) {
	(void)payload; (void)len;
	handle_state_log(m, handle);
	return 0;
}

/* State command jump table */
static state_handler_t state_handlers[CMD_COUNT] = {
	[CMD_STATE_BLUEPRINTS]   = wrap_blueprints,
	[CMD_STATE_FACES]      = wrap_faces,
	[CMD_STATE_LOGICS]       = wrap_logics,
	[CMD_STATE_PREFS]        = wrap_prefs,
	[CMD_STATE_REFRESH]      = wrap_refresh,
	[CMD_STATE_LANGUAGES]    = wrap_languages,
	[CMD_STATE_TRANSLATIONS] = wrap_translations,
	[CMD_STATE_FONTS]        = wrap_fonts,
	[CMD_STATE_SESSIONS]     = wrap_sessions,
	[CMD_STATE_NETWORK]      = wrap_network,
	[CMD_STATE_LOG]          = wrap_log,
};

int admin_state_handle(facaded_t *m, int handle, uint8_t cmd,
                       const uint8_t *payload, uint16_t len) {
	if (cmd >= CMD_COUNT || !state_handlers[cmd]) {
		log_warn("STATE: unknown cmd %d", cmd);
		return -1;
	}
	return state_handlers[cmd](m, handle, payload, len);
}
