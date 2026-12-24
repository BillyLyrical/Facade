/* bind_recv.c */
/* Message dispatch: recv_one routes to SM or data path. SM lives in
 * state/bind_sm.c — this file only stashes current_msg and calls sm_run. */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Dispatch: signal --- */

static void dispatch_signal(facade_bind_t *b, uint16_t surface_id,
                            const uint8_t *payload, uint16_t payload_len) {
	if (payload_len < 2) return;

	uint16_t name_len = bind_unpack_u16(payload);
	if (name_len + 2 > payload_len) return;

	char name[64];
	if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
	memcpy(name, payload + 2, name_len);
	name[name_len] = '\0';

	uint16_t off = 2 + name_len;
	if (off >= payload_len) return;

	uint8_t type = payload[off++];
	const void *val = &payload[off];
	uint16_t val_len = payload_len - off;

	log_info("SIGNAL_IN: signal='%s' type=%d val_len=%d surface=%u",
	         name, type, val_len, surface_id);

	for (int i = 0; i < b->signal_count; i++) {
		if (strcmp(b->signals[i].name, name) == 0) {
			log_debug("bind: dispatch signal '%s' → handler[%d] surface=%u",
			          name, i, surface_id);
			b->signals[i].fn(b, surface_id, name, type, val, val_len,
			                 b->signals[i].ud);
			return;
		}
	}

	log_warn("bind: no handler for signal '%s' (registered=%d surface=%u)",
	         name, b->signal_count, surface_id);
}

/* --- Dispatch: admin ACK (CMD_STATE_ACK) ---
 *
 * Wire: u8 ok + u16 le msg_len + msg bytes (send_ack / STATE_REFRESH).
 * Typed path is facade_bind_on_ack; raw frame still reaches on_state
 * when nobody registered on_ack (older clients / demonstrator).
 * Exclusive when both are set: ACK is a result, not a STATE_* dump. */

static void dispatch_ack(facade_bind_t *b, const uint8_t *payload,
                         uint16_t payload_len) {
	int ok = 0;
	char msg[256];

	msg[0] = '\0';
	if (payload_len >= 1) {
		ok = payload[0] ? 1 : 0;
		if (payload_len >= 3) {
			uint16_t mlen = bind_unpack_u16(payload + 1);
			const uint8_t *src = payload + 3;
			if (3u + mlen > payload_len)
				mlen = (uint16_t)(payload_len - 3);
			if (mlen >= sizeof(msg)) mlen = sizeof(msg) - 1;
			memcpy(msg, src, mlen);
			msg[mlen] = '\0';
		}
	}

	log_info("bind: ACK ok=%d msg='%s'", ok, msg);
	if (b->on_ack) {
		b->on_ack(b, ok, msg, b->ack_ud);
		return;
	}
	if (b->on_state)
		b->on_state(b, CMD_STATE_ACK, payload, payload_len, b->state_ud);
}

/* --- Dispatch: var --- */

static void dispatch_var(facade_bind_t *b, uint16_t surface_id,
                         const uint8_t *payload, uint16_t payload_len) {
	if (payload_len < 2) return;

	uint16_t name_len = bind_unpack_u16(payload);
	if (name_len + 2 > payload_len) return;

	char name[64];
	if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
	memcpy(name, payload + 2, name_len);
	name[name_len] = '\0';

	uint16_t off = 2 + name_len;
	if (off >= payload_len) return;

	uint8_t raw_type = payload[off++];
	/* TAG_FLAG_DEFAULT: Var default seed — value space only. Not a
	 * change, so no on_var. Live values always win (see origin). */
	int is_default = (raw_type & TAG_FLAG_DEFAULT) != 0;
	uint8_t type = raw_type & 0x7F;
	const void *val = &payload[off];
	uint16_t val_len = payload_len - off;

	/* Keep the var cache current so FACE_SWAP replay includes
	 * values the face pushed (e.g. facade-ctl set). */
	bind_surface_t *vs = bind_surface_find(b, surface_id);
	if (vs) {
		if (is_default)
			bind_var_cache_set_default(vs, name, type, val);
		else
			bind_var_cache_update(vs, name, type, val);
	}
	if (is_default)
		return;

	for (int i = 0; i < b->var_count; i++) {
		if (!b->vars[i].is_catchall && strcmp(b->vars[i].name, name) == 0) {
			b->vars[i].fn(b, surface_id, name, type, val, val_len,
			              b->vars[i].ud);
			return;
		}
	}

	for (int i = 0; i < b->var_count; i++) {
		if (b->vars[i].is_catchall) {
			b->vars[i].fn(b, surface_id, name, type, val, val_len,
			              b->vars[i].ud);
			return;
		}
	}
}

/* --- Receive (internal) --- */

/* Stash the in-flight frame and run one SM event. */
static void bind_sm_feed(facade_bind_t *b, uint8_t cmd, uint16_t session_id,
                         uint16_t surface_id, const uint8_t *payload,
                         uint16_t payload_len, uint8_t event) {
	b->current_msg.cmd = cmd;
	b->current_msg.session_id = session_id;
	b->current_msg.surface_id = surface_id;
	b->current_msg.payload = payload;
	b->current_msg.payload_len = payload_len;
	sm_run(&b->sm, event);
}

int bind_recv_one(facade_bind_t *b, ipc_client_t *src) {
	ipc_event_t *evt = ipc_client_read_event(src);
	if (!evt) return 0;

	if (evt->type == IPC_EVENT_DISCONNECT) {
		log_warn("bind_recv: DISCONNECT from %s (src=%p, conn=%p, surfaces=%d)",
		         src == b->conn ? "FACADED" : "FACE",
		         (void*)src, (void*)b->conn, b->surface_count);
		ipc_event_free(evt);
		if (src == b->conn) {
			sm_run(&b->sm, BIND_SM_EV_DISCONNECT);
			return FACADE_BIND_ERR_RECV;
		}
		return 0;
	}

	if (evt->type != IPC_EVENT_MSG || evt->len < WIRE_HEADER_SIZE) {
		ipc_event_free(evt);
		return 0;
	}

	const uint8_t *p = (const uint8_t *)evt->data;
	uint8_t cmd = p[0];
	if (cmd == CMD_EXPANDED) {
		log_warn("bind_recv: expanded frame (sasquatch), not mine");
		ipc_event_free(evt);
		return 0;
	}
	if (cmd == CMD_RELAY) {
		log_warn("bind_recv: relay frame (dexterity), not mine");
		ipc_event_free(evt);
		return 0;
	}
	if (cmd >= 0xE0) {
		log_error("bind_recv: private/unassigned cmd 0x%02X "
		          "(zone 0xE0-0xFE is unowned)", cmd);
		ipc_event_free(evt);
		return 0;
	}
	uint16_t session_id = (uint16_t)p[1] | ((uint16_t)p[2] << 8);
	uint8_t surface_id = p[3];
	const uint8_t *payload = p + WIRE_HEADER_SIZE;
	/* uint32, not uint16: capture PNGs exceed 64K and a truncated
	 * payload_len fails the bounds check, delivering png=NULL. */
	uint32_t payload_len = (uint32_t)(evt->len - WIRE_HEADER_SIZE);
	uint32_t wire_surface = (uint32_t)surface_id;

	int result = 0;

	if (src == b->conn) {
		switch (cmd) {
		case CMD_OK_HELLO:
			bind_sm_feed(b, cmd, session_id, surface_id,
			             payload, (uint16_t)payload_len, BIND_SM_EV_OK_HELLO);
			break;

		case CMD_OK_SURFACE:
			bind_sm_feed(b, cmd, session_id, surface_id,
			             payload, (uint16_t)payload_len, BIND_SM_EV_OK_SURFACE);
			break;

		case CMD_FACE_CRASHED:
			bind_sm_feed(b, cmd, session_id, surface_id,
			             payload, (uint16_t)payload_len, BIND_SM_EV_FACE_CRASHED);
			break;

		case CMD_LOG_LEVEL:
			/* Live relevel push (logging.md §Level). */
			if (payload_len >= 1) {
				int lv = payload[0];
				if (lv > 5) lv = 5;
				facade_log_set_level(lv);
				if (payload_len >= 4)
					facade_log_set_rollover(payload[1] ? 1 : 0,
					                        (int)payload[2] | ((int)payload[3] << 8));
			}
			break;

		case CMD_ERROR:
			if (payload_len >= 2) {
				uint16_t msg_len = bind_unpack_u16(payload);
				if (msg_len > 0 && (uint32_t)msg_len + 2 <= payload_len) {
					char err[256];
					if (msg_len >= sizeof(err)) msg_len = sizeof(err) - 1;
					memcpy(err, payload + 2, msg_len);
					err[msg_len] = '\0';
					log_error("bind: ERROR from facaded: %s", err);
				}
			}
			result = FACADE_BIND_ERR_PROTO;
			break;

		case CMD_FACE_SIGNAL:
			dispatch_signal(b, wire_surface, payload, (uint16_t)payload_len);
			break;

		case CMD_FACE_VAR:
			dispatch_var(b, wire_surface, payload, (uint16_t)payload_len);
			break;

		case CMD_BIND_OBSERVERS: {
			/* Gated-mirror (A1): broker reports who is watching this
			 * surface. count>0 opens the gate; replay=1 asks for a
			 * var_cache snapshot to dest (A3). */
			if (payload_len < 4) break;
			uint8_t count = payload[0];
			uint8_t replay = payload[1];
			uint16_t dest = bind_unpack_u16(payload + 2);
			bind_surface_t *s = bind_surface_find(b, (uint16_t)wire_surface);
			if (!s) break;
			s->observer_mirror = (count > 0);
			log_info("bind: OBSERVERS surface=%u count=%u mirror=%u replay=%u dest=%u",
			         wire_surface, count, s->observer_mirror, replay, dest);
			if (replay)
				bind_var_cache_snapshot(b, s, dest);
			break;
		}

		case CMD_LAST_SURFACE:
			/* Deprecated wire alias: older facaded. Same event as SURFACE_CLOSED. */
			/* fallthrough */
		case CMD_SURFACE_CLOSED:
			bind_sm_feed(b, cmd, session_id, surface_id,
			             payload, (uint16_t)payload_len, BIND_SM_EV_LAST_SURFACE);
			break;

		case CMD_STATE_ACK:
			dispatch_ack(b, payload, (uint16_t)payload_len);
			break;
		case CMD_STATE_BLUEPRINTS:
		case CMD_STATE_FACES:
		case CMD_STATE_LOGICS:
		case CMD_STATE_PREFS:
		case CMD_STATE_LANGUAGES:
		case CMD_STATE_TRANSLATIONS:
		case CMD_STATE_FONTS:
		case CMD_STATE_SESSIONS:
		case CMD_STATE_NETWORK:
		case CMD_STATE_LOG:
		case CMD_STATE_VARS:
			if (b->on_state)
				b->on_state(b, cmd, payload, (uint16_t)payload_len, b->state_ud);
			break;

		default:
			log_debug("bind: unknown cmd %d from facaded", cmd);
			break;
		}
	} else {
		switch (cmd) {
		case CMD_FACE_SIGNAL:
			dispatch_signal(b, wire_surface, payload, (uint16_t)payload_len);
			/* Live mirror to observers (A1); gated on observer_mirror. */
			bind_mirror_raw(b, bind_surface_find(b, (uint16_t)wire_surface),
			                cmd, payload, (uint16_t)payload_len);
			break;
		case CMD_FACE_VAR:
			dispatch_var(b, wire_surface, payload, (uint16_t)payload_len);
			bind_mirror_raw(b, bind_surface_find(b, (uint16_t)wire_surface),
			                cmd, payload, (uint16_t)payload_len);
			break;
		case CMD_CAPTURE_IMAGE: {
			if (payload_len < 4) break;
			uint32_t png_len = bind_unpack_u32(payload);
			const uint8_t *png = (png_len > 0 && 4 + png_len <= payload_len)
			                     ? payload + 4 : NULL;
			if (b->on_capture)
				b->on_capture(b, (uint16_t)wire_surface, png, png_len, b->capture_ud);
			break;
		}
		case CMD_CAPTURE_TEXT: {
			if (payload_len < 4) break;
			uint32_t text_len = bind_unpack_u32(payload);
			const char *text = (text_len > 0 && 4 + text_len <= payload_len)
			                   ? (const char *)(payload + 4) : NULL;
			if (b->on_capture_text)
				b->on_capture_text(b, (uint16_t)wire_surface, text, text_len,
				                   b->capture_text_ud);
			break;
		}
		default:
			log_debug("bind: unknown cmd %d from face", cmd);
			break;
		}
	}

	ipc_event_free(evt);
	return result;
}
