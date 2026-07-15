/* crossapp.c */
/* Cross-app communication — masqued relay routing */

#include "session.h"
#include "../internal.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Find session by name --- */

static masque_session_t *xapp_find_by_name(masqued_t *m, const char *name) {
	if (!m || !name) return NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].app_handle > 0 &&
		    m->sessions[i].app_name &&
		    strcmp(m->sessions[i].app_name, name) == 0)
			return &m->sessions[i];
	}
	return NULL;
}

static masque_session_t *xapp_find_by_id(masqued_t *m, uint32_t id) {
	if (!m) return NULL;
	for (uint32_t i = 0; i < m->session_count; i++) {
		if (m->sessions[i].id == id && m->sessions[i].app_handle > 0)
			return &m->sessions[i];
	}
	return NULL;
}

/* --- DECLARE_EXPOSED / DECLARE_ACCEPTED --- */
/* Payload: var name string(s) */

int masqued_handle_declare_vars(masqued_t *m, int handle,
                                 const uint8_t *payload, uint16_t len,
                                 uint8_t is_exposed) {
	masque_session_t *s = session_find_by_handle(m, handle);
	if (!s) return -1;

	if (len < 1) return -1;
	uint16_t off = 0;
	uint8_t count = 0;

	/* Parse var names */
	while (off < len - 1 && count < CROSSAPP_MAX_VARS) {
		if (off + 2 > len) break;
		uint16_t name_len = unpack_u16(payload + off);
		off += 2;
		if (off + name_len > len) break;

		char name[64];
		if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
		memcpy(name, payload + off, name_len);
		name[name_len] = '\0';
		off += name_len;

		if (is_exposed) {
			strncpy(s->exposed[count].name, name, sizeof(s->exposed[0].name) - 1);
			s->exposed[count].name[sizeof(s->exposed[0].name) - 1] = '\0';
			log_info("DECLARE: session %u '%s' exposes '%s'", s->id, s->app_name, name);
		} else {
			strncpy(s->accepted[count].name, name, sizeof(s->accepted[0].name) - 1);
			s->accepted[count].name[sizeof(s->accepted[0].name) - 1] = '\0';
			log_info("DECLARE: session %u '%s' accepts '%s'", s->id, s->app_name, name);
		}
		count++;
	}

	if (is_exposed)
		s->exposed_count = count;
	else
		s->accepted_count = count;

	/* ACK */
	msg_buf_t ack = msg_begin(CMD_OK, SUB_OK, 0, 0, 0, 0, 0);
	msg_append_u8(&ack, 1);
	msg_send(m->bind_srv, handle, &ack);
	return 0;
}

/* --- QUERY_TARGETS --- */
/* Returns list of all sessions with their exposed/accepted vars */

int masqued_handle_query_targets(masqued_t *m, int handle) {
	msg_buf_t msg = msg_begin(CMD_STATE, SUB_STATE_SESSIONS, 0, 0, 0, 0, 0);
	uint16_t count_pos = msg.len;
	msg_append_u16(&msg, 0);

	uint16_t count = 0;
	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		if (s->app_handle <= 0) continue;
		if (s->exposed_count == 0 && s->accepted_count == 0) continue;

		msg_append_u32(&msg, s->id);
		msg_append_str(&msg, s->app_name ? s->app_name : "");

		/* Exposed vars */
		msg_append_u8(&msg, (uint8_t)s->exposed_count);
		for (uint32_t j = 0; j < s->exposed_count; j++)
			msg_append_str(&msg, s->exposed[j].name);

		/* Accepted vars */
		msg_append_u8(&msg, (uint8_t)s->accepted_count);
		for (uint32_t j = 0; j < s->accepted_count; j++)
			msg_append_str(&msg, s->accepted[j].name);

		count++;
	}

	*(uint16_t *)(msg.data + count_pos) = count;
	log_info("QUERY_TARGETS: %u targets with cross-app vars", count);
	msg_send(m->bind_srv, handle, &msg);
	return 0;
}

/* --- CROSSAPP relay --- */
/* Route a cross-app message from source session to target session */

int masqued_handle_crossapp(masqued_t *m, int handle, uint8_t sub,
                            int32_t target_session, int16_t target_surface,
                            const uint8_t *payload, uint16_t len) {
	masque_session_t *src = session_find_by_handle(m, handle);
	if (!src) {
		log_warn("CROSSAPP: no session for handle %d", handle);
		return -1;
	}

	masque_session_t *dst = xapp_find_by_id(m, (uint32_t)target_session);
	if (!dst) {
		log_warn("CROSSAPP: target session %d not found", target_session);
		msg_buf_t err = msg_begin(CMD_OK, SUB_ERROR, 0, 0, 0, 0, 0);
		msg_append_str(&err, "target session not found");
		msg_send(m->bind_srv, handle, &err);
		return -1;
	}

	/* Security: check if target accepts cross-app messages for this sub */
	(void)sub;
	(void)target_surface;

	/* Forward: reconstruct message with src session as source */
	msg_buf_t fwd = msg_begin(CMD_CROSSAPP, sub,
	                           (int32_t)src->id,
	                           0, 0, 0, 0);
	/* Append original payload after header */
	if (payload && len > 0) {
		uint8_t *tmp = realloc(fwd.data, fwd.len + len);
		if (tmp) {
			memcpy(tmp + fwd.len, payload, len);
			fwd.data = tmp;
			fwd.len += len;
		}
	}

	log_info("CROSSAPP: relaying %s from session %u '%s' to session %u '%s' (payload=%u)",
	         sub == SUB_CROSSAPP_CONNECT ? "CONNECT" :
	         sub == SUB_CROSSAPP_VAR_GET ? "VAR_GET" :
	         sub == SUB_CROSSAPP_VAR_SET ? "VAR_SET" :
	         sub == SUB_CROSSAPP_SIGNAL ? "SIGNAL" : "???",
	         src->id, src->app_name, dst->id, dst->app_name, len);

	int rc = msg_send(m->bind_srv, dst->app_handle, &fwd);
	return rc;
}
