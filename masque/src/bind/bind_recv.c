/* bind_recv.c */
/* Message dispatch: recv_one, signal/var handlers, OK_SURFACE reconnect */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Dispatch: signal --- */

static void dispatch_signal(masque_bind_t *b, uint16_t surface_id,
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

	log_info("SIGNAL_IN: signal='%s' type=%d val_len=%d surface=%u", name, type, val_len, surface_id);

	for (int i = 0; i < b->signal_count; i++) {
		if (strcmp(b->signals[i].name, name) == 0) {
			b->signals[i].fn(b, surface_id, name, type, val, val_len,
			                 b->signals[i].ud);
			return;
		}
	}

	log_debug("bind: unhandled signal '%s'", name);
}

/* --- Dispatch: var --- */

static void dispatch_var(masque_bind_t *b, uint16_t surface_id,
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

/* --- Auto-connect to FACE --- */

static int auto_connect_face(masque_bind_t *b, uint16_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	if (payload_len < 2) {
		log_error("bind: OK_SURFACE payload too short: %u", payload_len);
		return MASQUE_BIND_ERR_PROTO;
	}

	uint16_t off = 0;
	if (off + 2 > payload_len) {
		log_error("bind: OK_SURFACE no room for uri_len");
		return MASQUE_BIND_ERR_PROTO;
	}

	uint16_t uri_len = bind_unpack_u16(payload + off);
	off += 2;
	if (off + uri_len > payload_len) {
		log_error("bind: OK_SURFACE uri_len=%u exceeds payload=%u", uri_len, payload_len);
		return MASQUE_BIND_ERR_PROTO;
	}

	char *uri = malloc(uri_len + 1);
	if (!uri) return MASQUE_BIND_ERR_NOMEM;
	memcpy(uri, payload + off, uri_len);
	uri[uri_len] = '\0';

	log_info("bind: OK_SURFACE surface=%u uri='%s'", surface_id, uri);

	ipc_client_t *face_conn = ipc_client_connect(uri);
	free(uri);

	if (!face_conn) {
		log_error("bind: failed to connect to FACE");
		return MASQUE_BIND_ERR_CONN;
	}

	pthread_mutex_lock(&b->send_lock);
	bind_surface_add(b, surface_id, face_conn);
	/* Set as active surface if first one */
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
	return 0;
}

/* --- Receive (internal) --- */

int bind_recv_one(masque_bind_t *b, ipc_client_t *src) {
	ipc_event_t *evt = ipc_client_read_event(src);
	if (!evt) return 0;

	if (evt->type == IPC_EVENT_DISCONNECT) {
		log_warn("bind_recv: DISCONNECT from %s (src=%p, conn=%p, surfaces=%d)",
		         src == b->conn ? "MASQUED" : "FACE",
		         (void*)src, (void*)b->conn, b->surface_count);
		ipc_event_free(evt);
		if (src == b->conn) {
			if (b->on_disconnected)
				b->on_disconnected(b, b->disconnected_ud);
			return MASQUE_BIND_ERR_RECV;
		}
		return 0;
	}

	if (evt->type != IPC_EVENT_MSG || evt->len < WIRE_HEADER_SIZE) {
		ipc_event_free(evt);
		return 0;
	}

	const uint8_t *p = (const uint8_t *)evt->data;
	uint8_t type = p[0];
	int32_t session_id = bind_unpack_i32(p + 1);
	int16_t surface_id = bind_unpack_i16(p + 5);
	uint8_t sub = p[7];
	uint8_t flags = p[8];
	int32_t seq = bind_unpack_i32(p + 9);
	int16_t corr_id = bind_unpack_i16(p + 13);
	(void)session_id; (void)flags; (void)seq; (void)corr_id;
	const uint8_t *payload = p + WIRE_HEADER_SIZE;
	uint16_t payload_len = (uint16_t)(evt->len - WIRE_HEADER_SIZE);
	uint32_t wire_surface = (uint32_t)(surface_id > 0 ? surface_id : -surface_id);

	int result = 0;

	if (src == b->conn) {
		/* Messages from MASQUED */
		switch (type) {
		case CMD_OK:
		switch (sub) {
		case SUB_OK_HELLO:
			if (payload_len >= 4) {
				b->session_id = bind_unpack_u32(payload);
				b->state = BIND_WAITING_READY;
				log_debug("bind: OK_HELLO, session=%u", b->session_id);
			}
			break;
		case SUB_OK_SURFACE: {
			/* OK_SURFACE: first connect or reconnect (hot reload) */
			bind_surface_t *existing = bind_surface_find(b, wire_surface);
			if (existing && existing->face_conn) {
				/* Reconnect: close old, open new */
				uint16_t uri_len = bind_unpack_u16(payload);
				if (uri_len + 2 > payload_len) break;
				char *uri = malloc(uri_len + 1);
				if (!uri) break;
				memcpy(uri, payload + 2, uri_len);
				uri[uri_len] = '\0';

				log_info("bind: OK_SURFACE reconnect surface=%u uri='%s'", wire_surface, uri);

				ipc_client_t *new_conn = ipc_client_connect(uri);
				free(uri);
				if (!new_conn) {
					log_error("bind: reconnect failed to connect");
					result = MASQUE_BIND_ERR_CONN;
					break;
				}

				pthread_mutex_lock(&b->send_lock);
				if (existing->face_conn) ipc_client_destroy(existing->face_conn);
				existing->face_conn = new_conn;
				pthread_mutex_unlock(&b->send_lock);

				/* Replay var cache */
				bind_var_cache_replay(existing);

				log_info("bind: reconnect complete for surface %u", wire_surface);
			} else {
				/* First connect */
				result = auto_connect_face(b, wire_surface, payload, payload_len);
			}
			break;
		}
		case SUB_FACE_CRASHED:
			b->state = BIND_DEAD;
			if (b->on_face_crashed)
				b->on_face_crashed(b, b->face_crashed_ud);
			log_warn("bind: FACE disconnected");
			break;
		case SUB_ERROR:
			if (payload_len >= 2) {
				uint16_t msg_len = bind_unpack_u16(payload);
				if (msg_len > 0 && msg_len + 2 <= payload_len) {
					char err[256];
					if (msg_len >= sizeof(err)) msg_len = sizeof(err) - 1;
					memcpy(err, payload + 2, msg_len);
					err[msg_len] = '\0';
					log_error("bind: ERROR from masqued: %s", err);
				}
			}
			result = MASQUE_BIND_ERR_PROTO;
			break;
		default:
			log_debug("bind: unknown CMD_OK sub %d", sub);
			break;
		}
		break;

		case CMD_FACE:
		switch (sub) {
		case SUB_FACE_SIGNAL:
			dispatch_signal(b, wire_surface, payload, payload_len);
			break;
		case SUB_FACE_VAR:
			dispatch_var(b, wire_surface, payload, payload_len);
			break;
		case SUB_FACE_CRASHED:
			b->state = BIND_DEAD;
			if (b->on_face_crashed)
				b->on_face_crashed(b, b->face_crashed_ud);
			log_warn("bind: FACE disconnected");
			break;
		default:
			log_debug("bind: unknown CMD_FACE sub %d from masqued", sub);
			break;
		}
		break;

		case CMD_SURFACE:
		switch (sub) {
		case SUB_LAST_SURFACE: {
			/* LAST_SURFACE: face closing, app must decide quit or register */
			uint32_t running = 0;
			if (payload_len >= 4)
				running = bind_unpack_u32(payload);
			log_info("bind: LAST_SURFACE surface=%u running=%u", wire_surface, running);
			if (b->on_last_surface)
				b->on_last_surface(b, (uint16_t)wire_surface, running, b->last_surface_ud);
			break;
		}
		default:
			log_debug("bind: unknown CMD_SURFACE sub %d from masqued", sub);
			break;
		}
		break;

		case CMD_CROSSAPP:
		/* Cross-app message relayed from another app via masqued */
		if (b->on_crossapp) {
			/* payload: [name] [type] [value] — same format as signal/var */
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

		case CMD_STATE:
		switch (sub) {
		case SUB_STATE_ACK:
			if (b->on_ack && payload_len >= 1) {
				int ok = payload[0];
				const char *msg = "";
				if (payload_len >= 3) {
					uint16_t ml = bind_unpack_u16(payload + 1);
					if (ml > 0 && ml + 2 <= payload_len) {
						static char ack_buf[256];
						if (ml >= sizeof(ack_buf)) ml = sizeof(ack_buf) - 1;
						memcpy(ack_buf, payload + 3, ml);
						ack_buf[ml] = '\0';
						msg = ack_buf;
					}
				}
				b->on_ack(b, ok, msg, b->ack_ud);
			}
			break;
		case SUB_STATE_BLUEPRINTS:
		case SUB_STATE_FACADES:
		case SUB_STATE_LOGICS:
		case SUB_STATE_PREFS:
		case SUB_STATE_LANGUAGES:
		case SUB_STATE_TRANSLATIONS:
			if (b->on_state)
				b->on_state(b, type, sub, payload, payload_len, b->state_ud);
			break;
		default:
			log_debug("bind: unknown CMD_STATE sub %d", sub);
			break;
		}
		break;

		default:
			log_debug("bind: unknown msg type %d sub %d from masqued", type, sub);
			break;
		}
	} else {
		/* Messages from FACE */
		switch (type) {
		case CMD_FACE:
		switch (sub) {
		case SUB_FACE_SIGNAL:
			dispatch_signal(b, wire_surface, payload, payload_len);
			break;
		case SUB_FACE_VAR:
			dispatch_var(b, wire_surface, payload, payload_len);
			break;
		default:
			log_debug("bind: unknown CMD_FACE sub %d from face", sub);
			break;
		}
		break;

		default:
			log_debug("bind: unknown msg type %d sub %d from face", type, sub);
			break;
		}
	}

	ipc_event_free(evt);
	return result;
}
