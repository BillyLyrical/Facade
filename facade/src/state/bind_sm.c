/* bind_sm.c — bind library connection SM. THE SM IS THE LOGIC.
 *
 * Entry-action style (com/sm.c commits next state BEFORE the handler):
 * each handler does its real work — parse current_msg, connect the face
 * socket, fire callbacks — then returns 0. Dispatch in bind_recv.c only
 * stashes current_msg and calls sm_run(). See facade/src/state/state.h
 * for the full contract and facade/doc/writing_states.md for the guide.
 *
 * Tricky: OK_SURFACE covers two shapes — first connect (auto_connect_face)
 * and reconnect of an existing surface (hot reload / face swap). Both land
 * in the same handler via current_msg; the handler picks the path from the
 * surface table. LAST_SURFACE and SURFACE_CLOSED share one event for the
 * same reason (deprecated alias); the handler splits them on current_msg.cmd.
 */

#include "../bind/bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Surface-ready (after list add + reloading clear) --- */

/* Fire ready after list add + reloading clear. Call without send_lock held
 * (app may send from the callback). */
static void fire_surface_ready(facade_bind_t *b, uint16_t surface_id, uint8_t reason) {
	if (b->reloading) {
		b->reloading = 0;
		log_info("bind: reload complete, surface %u ready", surface_id);
	}
	if (b->on_surface_ready)
		b->on_surface_ready(b, surface_id, reason, b->surface_ready_ud);
}

/* --- First-connect path of OK_SURFACE --- */

static void auto_connect_face(facade_bind_t *b, uint16_t surface_id,
                              const uint8_t *payload, uint16_t payload_len) {
	if (payload_len < 2) {
		log_error("bind: OK_SURFACE payload too short: %u", payload_len);
		return;
	}

	uint16_t off = 0;
	if (off + 2 > payload_len) {
		log_error("bind: OK_SURFACE no room for uri_len");
		return;
	}

	uint16_t uri_len = bind_unpack_u16(payload + off);
	off += 2;
	if (off + uri_len > payload_len) {
		log_error("bind: OK_SURFACE uri_len=%u exceeds payload=%u", uri_len, payload_len);
		return;
	}

	char *uri = malloc(uri_len + 1);
	if (!uri) return;
	memcpy(uri, payload + off, uri_len);
	uri[uri_len] = '\0';
	off += uri_len;

	/* Phase 3: trailing u8 reason (REASON_NONE if absent). */
	uint8_t reason = REASON_NONE;
	if (off < payload_len)
		reason = payload[off];

	log_info("bind: OK_SURFACE surface=%u uri='%s' reason=%s",
	         surface_id, uri, reason_name(reason));

	/* N2 remote face: peer:// — no direct face_conn; vars go via bind. */
	if (strncmp(uri, "peer://", 7) == 0) {
		free(uri);
		pthread_mutex_lock(&b->send_lock);
		bind_surface_add(b, surface_id, NULL);
		if (b->active_surface_idx < 0) {
			for (int i = 0; i < b->surface_count; i++) {
				if (b->surfaces[i].surface_id == surface_id) {
					b->active_surface_idx = i;
					break;
				}
			}
		}
		pthread_mutex_unlock(&b->send_lock);
		log_info("bind: remote face surface=%u (broker-mediated vars)",
		         surface_id);
		fire_surface_ready(b, surface_id, reason);
		return;
	}

	ipc_client_t *face_conn = ipc_client_connect(uri);
	free(uri);

	if (!face_conn) {
		log_error("bind: failed to connect to FACE");
		return;
	}

	pthread_mutex_lock(&b->send_lock);
	bind_surface_add(b, surface_id, face_conn);
	if (b->active_surface_idx < 0) {
		for (int i = 0; i < b->surface_count; i++) {
			if (b->surfaces[i].surface_id == surface_id) {
				b->active_surface_idx = i;
				break;
			}
		}
	}
	pthread_mutex_unlock(&b->send_lock);

	log_info("bind: connected to FACE, surface=%u (total surfaces: %d)",
	         surface_id, b->surface_count);
	fire_surface_ready(b, surface_id, reason);
}

/* --- Entry actions --- */

/* OK_HELLO: stash session id from the payload, apply the pushed log
 * policy (logging.md §Level — facaded owns it, push is the live channel).
 * Payload: [u32 session][u8 level][u8 rollover][u16 retention]. */
static int bind_sm_on_ok_hello(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	struct bind_msg *m = &b->current_msg;
	if (m->payload_len >= 4) {
		b->session_id = bind_unpack_u32(m->payload);
		facade_log_set_session(b->session_id);
		if (m->payload_len >= 5) {
			int lv = m->payload[4];
			if (lv > 5) lv = 5;
			facade_log_set_level(lv);
		}
		if (m->payload_len >= 8) {
			int roll = m->payload[5] ? 1 : 0;
			int keep = bind_unpack_u16(m->payload + 6);
			facade_log_set_rollover(roll, keep);
		}
		log_debug("bind: OK_HELLO, session=%u", b->session_id);
	}
	return 0;
}

/* OK_SURFACE: reconnect an existing surface, else first-connect. */
static int bind_sm_on_ok_surface(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	struct bind_msg *m = &b->current_msg;
	uint16_t wire_surface = m->surface_id;

	/* Mis-route probe: wire session vs this bind's session. */
	log_info("bind: OK_SURFACE wire=s%u/%u this_session=%u surface=%u",
	         m->session_id, wire_surface, b->session_id, wire_surface);

	bind_surface_t *existing = bind_surface_find(b, wire_surface);
	if (existing && existing->face_conn) {
		uint16_t uri_len = bind_unpack_u16(m->payload);
		if (uri_len + 2 > m->payload_len) return 0;
		char *uri = malloc(uri_len + 1);
		if (!uri) return 0;
		memcpy(uri, m->payload + 2, uri_len);
		uri[uri_len] = '\0';

		uint8_t reason = REASON_NONE;
		if ((uint32_t)(2 + uri_len) < m->payload_len)
			reason = m->payload[2 + uri_len];

		log_info("bind: OK_SURFACE reconnect surface=%u uri='%s' reason=%s",
		         wire_surface, uri, reason_name(reason));

		ipc_client_t *new_conn = ipc_client_connect(uri);
		free(uri);
		if (!new_conn) {
			log_error("bind: reconnect failed to connect");
			return 0;
		}

		pthread_mutex_lock(&b->send_lock);
		if (existing->face_conn) ipc_client_destroy(existing->face_conn);
		existing->face_conn = new_conn;
		pthread_mutex_unlock(&b->send_lock);

		bind_var_cache_replay(existing);

		log_info("bind: reconnect complete for surface %u", wire_surface);
		fire_surface_ready(b, wire_surface, reason);
		return 0;
	}

	auto_connect_face(b, wire_surface, m->payload, m->payload_len);
	return 0;
}

/* FACE_CRASHED: notify the app unless a reload is in flight. */
static int bind_sm_on_crashed(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	if (b->reloading) {
		log_info("bind: FACE crashed during reload, ignoring");
		return 0;
	}
	if (b->on_face_crashed)
		b->on_face_crashed(b, b->face_crashed_ud);
	return 0;
}

/* LAST_SURFACE / SURFACE_CLOSED: drop the surface, fire on_surface_closed. */
static int bind_sm_on_last_surface(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	struct bind_msg *m = &b->current_msg;
	uint16_t wire_surface = m->surface_id;
	const uint8_t *payload = m->payload;
	uint16_t payload_len = m->payload_len;

	uint8_t reason = REASON_NONE;
	uint8_t remaining = 0;
	const char *text = "";
	char text_buf[256];
	text_buf[0] = '\0';
	uint16_t off = 0;

	if (m->cmd == CMD_LAST_SURFACE) {
		/* Old payload: u32 running. */
		uint32_t running = 0;
		if (payload_len >= 4)
			running = bind_unpack_u32(payload);
		remaining = running > 255 ? 255 : (uint8_t)running;
		reason = REASON_NONE;
	} else {
		if (payload_len >= 1) reason = payload[off++];
		if (payload_len >= 2) remaining = payload[off++];
		if (off + 2 <= payload_len) {
			uint16_t tlen = bind_unpack_u16(payload + off);
			off += 2;
			if (off + tlen <= payload_len) {
				size_t n = tlen < sizeof(text_buf) - 1 ? tlen : sizeof(text_buf) - 1;
				memcpy(text_buf, payload + off, n);
				text_buf[n] = '\0';
				text = text_buf;
			}
		}
	}

	log_info("bind: SURFACE_CLOSED surface=%u reason=%s remaining=%u text='%s'",
	         wire_surface, reason_name(reason), remaining, text);

	/* Keep list truth: drop sid if still present (app-initiated
	 * close already removed it — avoid double-notify). Never fire
	 * mid-reload; old closes must not look like "last window". */
	int was_known = bind_surface_find(b, wire_surface) != NULL;
	if (was_known)
		bind_surface_remove(b, wire_surface);
	if (!b->reloading && was_known && b->on_surface_closed)
		b->on_surface_closed(b, wire_surface, reason,
		                     remaining, text, b->surface_closed_ud);
	else if (b->reloading)
		log_info("bind: SURFACE_CLOSED %u suppressed (reloading)",
		         wire_surface);
	return 0;
}

/* DISCONNECT: clear the reload gate, notify the app. */
static int bind_sm_on_disconnect(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	/* Safety: never leave reload gate stuck if facaded dies mid-swap. */
	b->reloading = 0;
	if (b->on_disconnected)
		b->on_disconnected(b, b->disconnected_ud);
	return 0;
}

/* --- Names (logs: SM: STATE + EVENT → NEXT) --- */

const char *bind_state_names[BIND_SM_STATE_COUNT] = {
	[BIND_SM_DEAD]          = "DEAD",
	[BIND_SM_WAITING_HELLO] = "WAITING_HELLO",
	[BIND_SM_WAITING_READY] = "WAITING_READY",
	[BIND_SM_RUNNING]       = "RUNNING",
	[BIND_SM_CRASHED]       = "CRASHED",
};

const char *bind_event_names[BIND_SM_EV_COUNT] = {
	[BIND_SM_EV_OK_HELLO]      = "OK_HELLO",
	[BIND_SM_EV_OK_SURFACE]    = "OK_SURFACE",
	[BIND_SM_EV_FACE_CRASHED]  = "FACE_CRASHED",
	[BIND_SM_EV_LAST_SURFACE]  = "LAST_SURFACE",
	[BIND_SM_EV_DISCONNECT]    = "DISCONNECT",
};

/* --- Table --- */

const sm_transition_t bind_sm_table[BIND_SM_STATE_COUNT][BIND_SM_EV_COUNT] = {
	[BIND_SM_DEAD] = {
		[BIND_SM_EV_DISCONNECT] = { bind_sm_on_disconnect, BIND_SM_DEAD },
	},
	[BIND_SM_WAITING_HELLO] = {
		[BIND_SM_EV_OK_HELLO] = { bind_sm_on_ok_hello, BIND_SM_WAITING_READY },
		[BIND_SM_EV_DISCONNECT] = { bind_sm_on_disconnect, BIND_SM_DEAD },
	},
	[BIND_SM_WAITING_READY] = {
		[BIND_SM_EV_OK_SURFACE] = { bind_sm_on_ok_surface, BIND_SM_RUNNING },
		[BIND_SM_EV_DISCONNECT] = { bind_sm_on_disconnect, BIND_SM_DEAD },
	},
	[BIND_SM_RUNNING] = {
		[BIND_SM_EV_FACE_CRASHED] = { bind_sm_on_crashed, BIND_SM_CRASHED },
		[BIND_SM_EV_LAST_SURFACE] = { bind_sm_on_last_surface, BIND_SM_RUNNING },
		[BIND_SM_EV_OK_SURFACE]   = { bind_sm_on_ok_surface, BIND_SM_RUNNING },
		[BIND_SM_EV_DISCONNECT]   = { bind_sm_on_disconnect, BIND_SM_DEAD },
	},
};
