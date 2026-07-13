/* bind_recv.c */
/* Message dispatch: recv_one, signal/var handlers, MSG_RECONNECT */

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
		ipc_event_free(evt);
		if (b->on_disconnected)
			b->on_disconnected(b, b->disconnected_ud);
		return MASQUE_BIND_ERR_RECV;
	}

	if (evt->type != IPC_EVENT_MSG || evt->len < 3) {
		ipc_event_free(evt);
		return 0;
	}

	const uint8_t *p = (const uint8_t *)evt->data;
	uint8_t msg_type = p[0];
	uint16_t msg_surface_id = bind_unpack_u16(p + 1);
	const uint8_t *payload = p + 3;
	uint16_t payload_len = (uint16_t)(evt->len - 3);

	int result = 0;

	if (src == b->conn) {
		/* Messages from MASQUED */
		switch (msg_type) {
		case MSG_OK_GET_READY:
			if (payload_len >= 4) {
				b->session_id = bind_unpack_u32(payload);
				b->state = BIND_WAITING_READY;
				log_debug("bind: OK_GET_READY, session=%u", b->session_id);
			}
			break;
		case MSG_OK_SURFACE:
			result = auto_connect_face(b, msg_surface_id, payload, payload_len);
			break;
		case MSG_FACE_CRASHED:
			b->state = BIND_DEAD;
			if (b->on_face_crashed)
				b->on_face_crashed(b, b->face_crashed_ud);
			log_warn("bind: FACE disconnected");
			break;
		case MSG_RECONNECT: {
				uint16_t uri_len = bind_unpack_u16(payload);
				if (uri_len + 2 > payload_len) break;
				char *uri = malloc(uri_len + 1);
				if (!uri) break;
				memcpy(uri, payload + 2, uri_len);
				uri[uri_len] = '\0';

				log_info("bind: MSG_RECONNECT surface=%u uri='%s'", msg_surface_id, uri);

				ipc_client_t *new_conn = ipc_client_connect(uri);
				free(uri);
				if (!new_conn) {
					log_error("bind: RECONNECT failed to connect");
					result = MASQUE_BIND_ERR_CONN;
					break;
				}

				pthread_mutex_lock(&b->send_lock);
				bind_surface_t *s = bind_surface_find(b, msg_surface_id);
				if (s) {
					if (s->face_conn) ipc_client_destroy(s->face_conn);
					s->face_conn = new_conn;
				} else {
					bind_surface_add(b, msg_surface_id, new_conn);
				}
				pthread_mutex_unlock(&b->send_lock);

				/* Replay only this surface's var cache */
				s = bind_surface_find(b, msg_surface_id);
				if (s) bind_var_cache_replay(s);

				log_info("bind: RECONNECT complete for surface %u", msg_surface_id);
			}
			break;
		case MSG_CMD_ACK:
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
		case MSG_STATE_BLUEPRINTS:
		case MSG_STATE_FACADES:
		case MSG_STATE_LOGICS:
		case MSG_STATE_PREFS:
		case MSG_STATE_LANGUAGES:
		case MSG_STATE_TRANSLATIONS:
			if (b->on_state)
				b->on_state(b, msg_type, payload, payload_len, b->state_ud);
			break;
		case MSG_ERROR:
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
		}
	} else {
		/* Messages from FACE */
		switch (msg_type) {
		case MSG_FACE_SIGNAL:
			dispatch_signal(b, msg_surface_id, payload, payload_len);
			break;
		case MSG_FACE_VAR:
			dispatch_var(b, msg_surface_id, payload, payload_len);
			break;
		default:
			log_debug("bind: unknown FACE msg type %d", msg_type);
			break;
		}
	}

	ipc_event_free(evt);
	return result;
}
