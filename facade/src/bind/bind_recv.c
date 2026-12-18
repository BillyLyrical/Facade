/* bind_recv.c */
/* Message dispatch: recv_one, signal/var handlers, OK_SURFACE reconnect */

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

	uint8_t type = payload[off++];
	const void *val = &payload[off];
	uint16_t val_len = payload_len - off;

	/* Keep the var cache current so FACE_SWAP replay includes
	 * values the face pushed (e.g. facade-ctl set). */
	bind_surface_t *vs = bind_surface_find(b, surface_id);
	if (vs) bind_var_cache_update(vs, name, type, val);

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

/* --- State machine handlers --- */

static int bind_sm_on_ok_hello(void *ctx, uint8_t event) {
	(void)ctx; (void)event;
	/* Work done in bind_recv_one before sm_run */
	return 0;
}

static int bind_sm_on_ok_surface(void *ctx, uint8_t event) {
	(void)event;
	/* reloading is cleared in fire_surface_ready after the surface is
	 * in the list — not here, so ready never sees a half-updated state. */
	(void)ctx;
	return 0;
}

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

static int bind_sm_on_last_surface(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	if (b->reloading) {
		log_info("bind: LAST_SURFACE during reload, ignoring");
		return 0;
	}
	/* Actual callback fired in bind_recv_one before sm_run */
	return 0;
}

static int bind_sm_on_disconnect(void *ctx, uint8_t event) {
	(void)event;
	facade_bind_t *b = ctx;
	/* Safety: never leave reload gate stuck if facaded dies mid-swap. */
	b->reloading = 0;
	if (b->on_disconnected)
		b->on_disconnected(b, b->disconnected_ud);
	return 0;
}

/* --- State machine table --- */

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

/* --- Auto-connect to FACE --- */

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

static int auto_connect_face(facade_bind_t *b, uint16_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	if (payload_len < 2) {
		log_error("bind: OK_SURFACE payload too short: %u", payload_len);
		return FACADE_BIND_ERR_PROTO;
	}

	uint16_t off = 0;
	if (off + 2 > payload_len) {
		log_error("bind: OK_SURFACE no room for uri_len");
		return FACADE_BIND_ERR_PROTO;
	}

	uint16_t uri_len = bind_unpack_u16(payload + off);
	off += 2;
	if (off + uri_len > payload_len) {
		log_error("bind: OK_SURFACE uri_len=%u exceeds payload=%u", uri_len, payload_len);
		return FACADE_BIND_ERR_PROTO;
	}

	char *uri = malloc(uri_len + 1);
	if (!uri) return FACADE_BIND_ERR_NOMEM;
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
		b->state = BIND_RUNNING;
		pthread_mutex_unlock(&b->send_lock);
		log_info("bind: remote face surface=%u (broker-mediated vars)",
		         surface_id);
		fire_surface_ready(b, surface_id, reason);
		return 0;
	}

	ipc_client_t *face_conn = ipc_client_connect(uri);
	free(uri);

	if (!face_conn) {
		log_error("bind: failed to connect to FACE");
		return FACADE_BIND_ERR_CONN;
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
	b->state = BIND_RUNNING;
	pthread_mutex_unlock(&b->send_lock);

	log_info("bind: connected to FACE, surface=%u (total surfaces: %d)",
	         surface_id, b->surface_count);
	fire_surface_ready(b, surface_id, reason);
	return 0;
}

/* --- Receive (internal) --- */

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
	int8_t cmd_raw = (int8_t)p[0];
	if (cmd_raw < 0) {
		log_warn("bind_recv: expanded header not yet implemented (cmd=%d)", cmd_raw);
		ipc_event_free(evt);
		return 0;
	}
	uint8_t cmd = (uint8_t)cmd_raw;
	uint16_t session_id = (uint16_t)p[1] | ((uint16_t)p[2] << 8);
	uint8_t surface_id = p[3];
	(void)session_id;
	const uint8_t *payload = p + WIRE_HEADER_SIZE;
	uint16_t payload_len = (uint16_t)(evt->len - WIRE_HEADER_SIZE);
	uint32_t wire_surface = (uint32_t)surface_id;

	int result = 0;

	if (src == b->conn) {
		switch (cmd) {
		case CMD_OK_HELLO:
			if (payload_len >= 4) {
				b->session_id = bind_unpack_u32(payload);
				facade_log_set_session(b->session_id);
				log_debug("bind: OK_HELLO, session=%u", b->session_id);
			}
			sm_run(&b->sm, BIND_SM_EV_OK_HELLO);
			break;

		case CMD_OK_SURFACE: {
			/* Mis-route probe: wire session vs this bind's session. */
			log_info("bind: OK_SURFACE wire=s%u/%u this_session=%u surface=%u",
			         session_id, wire_surface, b->session_id, wire_surface);
			bind_surface_t *existing = bind_surface_find(b, wire_surface);
			if (existing && existing->face_conn) {
				uint16_t uri_len = bind_unpack_u16(payload);
				if (uri_len + 2 > payload_len) break;
				char *uri = malloc(uri_len + 1);
				if (!uri) break;
				memcpy(uri, payload + 2, uri_len);
				uri[uri_len] = '\0';

				uint8_t reason = REASON_NONE;
				if ((uint32_t)(2 + uri_len) < payload_len)
					reason = payload[2 + uri_len];

				log_info("bind: OK_SURFACE reconnect surface=%u uri='%s' reason=%s",
				         wire_surface, uri, reason_name(reason));

				ipc_client_t *new_conn = ipc_client_connect(uri);
				free(uri);
				if (!new_conn) {
					log_error("bind: reconnect failed to connect");
					result = FACADE_BIND_ERR_CONN;
					break;
				}

				pthread_mutex_lock(&b->send_lock);
				if (existing->face_conn) ipc_client_destroy(existing->face_conn);
				existing->face_conn = new_conn;
				pthread_mutex_unlock(&b->send_lock);

				bind_var_cache_replay(existing);

				log_info("bind: reconnect complete for surface %u", wire_surface);
				fire_surface_ready(b, (uint16_t)wire_surface, reason);
			} else {
				result = auto_connect_face(b, wire_surface, payload, payload_len);
			}
			sm_run(&b->sm, BIND_SM_EV_OK_SURFACE);
			break;
		}

		case CMD_FACE_CRASHED:
			sm_run(&b->sm, BIND_SM_EV_FACE_CRASHED);
			break;

		case CMD_ERROR:
			if (payload_len >= 2) {
				uint16_t msg_len = bind_unpack_u16(payload);
				if (msg_len > 0 && msg_len + 2 <= payload_len) {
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
			dispatch_signal(b, wire_surface, payload, payload_len);
			break;

		case CMD_FACE_VAR:
			dispatch_var(b, wire_surface, payload, payload_len);
			break;

		case CMD_LAST_SURFACE:
			/* Deprecated wire alias: older facaded. Same callback as SURFACE_CLOSED. */
			/* fallthrough */
		case CMD_SURFACE_CLOSED: {
			uint8_t reason = REASON_NONE;
			uint8_t remaining = 0;
			const char *text = "";
			char text_buf[256];
			text_buf[0] = '\0';
			uint16_t off = 0;
			if (cmd == CMD_LAST_SURFACE) {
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
			{
				int was_known = bind_surface_find(b, (uint16_t)wire_surface) != NULL;
				if (was_known)
					bind_surface_remove(b, (uint16_t)wire_surface);
				if (!b->reloading && was_known && b->on_surface_closed)
					b->on_surface_closed(b, (uint16_t)wire_surface, reason,
					                     remaining, text, b->surface_closed_ud);
				else if (b->reloading)
					log_info("bind: SURFACE_CLOSED %u suppressed (reloading)",
					         wire_surface);
			}
			sm_run(&b->sm, BIND_SM_EV_LAST_SURFACE);
			break;
		}

		case CMD_STATE_ACK:
		case CMD_STATE_BLUEPRINTS:
		case CMD_STATE_FACES:
		case CMD_STATE_LOGICS:
		case CMD_STATE_PREFS:
		case CMD_STATE_LANGUAGES:
		case CMD_STATE_TRANSLATIONS:
		case CMD_STATE_FONTS:
		case CMD_STATE_SESSIONS:
		case CMD_STATE_VARS:
			if (b->on_state)
				b->on_state(b, cmd, payload, payload_len, b->state_ud);
			break;

		case CMD_CROSSAPP_CONNECT:
		case CMD_CROSSAPP_VAR_GET:
		case CMD_CROSSAPP_VAR_SET:
		case CMD_CROSSAPP_SIGNAL:
			if (b->on_crossapp) {
				if (payload_len >= 2) {
					uint16_t name_len = bind_unpack_u16(payload);
					if (name_len + 2 <= payload_len) {
						char name[64];
						if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
						memcpy(name, payload + 2, name_len);
						name[name_len] = '\0';

						uint16_t off = 2 + name_len;
						uint8_t val_type = 0;
						const void *val = NULL;
						uint16_t val_len = 0;
						if (off < payload_len) {
							val_type = payload[off++];
							val = &payload[off];
							val_len = payload_len - off;
						}
						b->on_crossapp(b, (uint16_t)session_id, name, val_type,
						               val, val_len, b->crossapp_ud);
					}
				}
			} else {
				log_debug("bind: CROSSAPP message but no callback registered");
			}
			break;

		default:
			log_debug("bind: unknown cmd %d from facaded", cmd);
			break;
		}
	} else {
		switch (cmd) {
		case CMD_FACE_SIGNAL:
			dispatch_signal(b, wire_surface, payload, payload_len);
			break;
		case CMD_FACE_VAR:
			dispatch_var(b, wire_surface, payload, payload_len);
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
		default:
			log_debug("bind: unknown cmd %d from face", cmd);
			break;
		}
	}

	ipc_event_free(evt);
	return result;
}
