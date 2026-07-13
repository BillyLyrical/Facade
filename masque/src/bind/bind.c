/* bind.c */
/* App-facing library — all protocol complexity lives here */

#define _POSIX_C_SOURCE 200809L
#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <errno.h>

/* --- Pack/unpack --- */

static void pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

static uint16_t unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

/* --- Value packing --- */

static size_t value_size(uint8_t type, const void *val) {
	switch (type) {
	case TAG_INT:    return 8;
	case TAG_FLOAT:  return 8;
	case TAG_BOOL:   return 1;
	case TAG_STRING: return val ? strlen((const char *)val) + 1 : 1;
	default: return 0;
	}
}

static void pack_value(uint8_t *buf, uint8_t type, const void *val) {
	switch (type) {
	case TAG_INT: {
		int64_t v = *(const int32_t *)val;
		for (int i = 0; i < 8; i++)
			buf[i] = (uint8_t)((v >> (i * 8)) & 0xFF);
		break;
	}
	case TAG_FLOAT: {
		uint64_t v;
		memcpy(&v, val, 8);
		for (int i = 0; i < 8; i++)
			buf[i] = (uint8_t)((v >> (i * 8)) & 0xFF);
		break;
	}
	case TAG_BOOL:
		buf[0] = *(const uint8_t *)val ? 1 : 0;
		break;
	case TAG_STRING: {
		const char *s = val ? (const char *)val : "";
		uint32_t len = (uint32_t)strlen(s);
		memcpy(buf, s, len);
		buf[len] = '\0';
		break;
	}
	default:
		break;
	}
}

/* --- Message builder --- */

static uint8_t *build_msg(uint8_t msg_type, uint16_t surface_id,
                           const void *extra, uint16_t extra_len,
                           uint32_t *out_len) {
	uint32_t len = 1 + 2 + extra_len;
	uint8_t *buf = malloc(len);
	if (!buf) { *out_len = 0; return NULL; }
	buf[0] = msg_type;
	pack_u16(buf + 1, surface_id);
	if (extra && extra_len > 0)
		memcpy(buf + 3, extra, extra_len);
	*out_len = len;
	return buf;
}

static int append_str(uint8_t **buf, uint32_t *len, const char *s) {
	uint16_t slen = s ? (uint16_t)strlen(s) : 0;
	uint8_t *tmp = realloc(*buf, *len + 2 + slen);
	if (!tmp) return -1;
	pack_u16(tmp + *len, slen);
	if (slen > 0)
		memcpy(tmp + *len + 2, s, slen);
	*buf = tmp;
	*len += 2 + slen;
	return 0;
}

static int append_u8(uint8_t **buf, uint32_t *len, uint8_t val) {
	uint8_t *tmp = realloc(*buf, *len + 1);
	if (!tmp) return -1;
	tmp[*len] = val;
	*buf = tmp;
	(*len)++;
	return 0;
}

static int append_value(uint8_t **buf, uint32_t *len,
                        uint8_t type, const void *val) {
	size_t vlen = value_size(type, val);
	if (vlen == 0) return -1;
	uint8_t *tmp = realloc(*buf, *len + vlen);
	if (!tmp) return -1;
	pack_value(tmp + *len, type, val);
	*buf = tmp;
	*len += vlen;
	return 0;
}

/* --- Var cache --- */

static int send_to_face(masque_bind_t *b, uint8_t msg_type,
                        const char *name, uint8_t type, const void *val);

static void var_cache_update(masque_bind_t *b, const char *name,
                             uint8_t type, const void *val) {
	if (!b || !name) return;

	/* Find existing entry */
	for (int i = 0; i < b->var_cache_count; i++) {
		if (strcmp(b->var_cache[i].name, name) == 0) {
			free(b->var_cache[i].val);
			b->var_cache[i].type = type;
			size_t vlen = value_size(type, val);
			b->var_cache[i].val = vlen > 0 ? malloc(vlen) : NULL;
			if (b->var_cache[i].val && val)
				pack_value(b->var_cache[i].val, type, val);
			b->var_cache[i].val_len = (uint16_t)vlen;
			return;
		}
	}

	/* Insert new entry */
	if (b->var_cache_count >= BIND_VAR_CACHE) return;
	var_cache_entry_t *e = &b->var_cache[b->var_cache_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->type = type;
	size_t vlen = value_size(type, val);
	e->val = vlen > 0 ? malloc(vlen) : NULL;
	if (e->val && val)
		pack_value(e->val, type, val);
	e->val_len = (uint16_t)vlen;
}

static void var_cache_free(masque_bind_t *b) {
	if (!b) return;
	for (int i = 0; i < b->var_cache_count; i++)
		free(b->var_cache[i].val);
	b->var_cache_count = 0;
}

static void var_cache_replay(masque_bind_t *b) {
	if (!b || !b->face_conn) return;
	log_info("bind: replaying %d cached vars", b->var_cache_count);
	for (int i = 0; i < b->var_cache_count; i++) {
		var_cache_entry_t *e = &b->var_cache[i];
		send_to_face(b, MSG_FACE_VAR, e->name, e->type, e->val);
	}
}

/* --- Connection --- */

masque_bind_t *masque_bind_connect(const char *masqued_uri) {
	if (!masqued_uri) return NULL;

	masque_bind_t *b = calloc(1, sizeof(*b));
	if (!b) return NULL;

	b->conn = ipc_client_connect(masqued_uri);
	if (!b->conn) {
		free(b);
		return NULL;
	}

	b->state = BIND_CONNECTING;
	log_info("bind: connected to %s", masqued_uri);
	return b;
}

void masque_bind_disconnect(masque_bind_t *b) {
	if (!b) return;
	var_cache_free(b);
	if (b->face_conn) ipc_client_destroy(b->face_conn);
	if (b->conn) ipc_client_destroy(b->conn);
	free(b);
	log_info("bind: disconnected");
}

int masque_bind_fd(const masque_bind_t *b) {
	if (!b) return -1;
	if (b->face_conn)
		return ipc_client_get_event_fd(b->face_conn);
	return b->conn ? ipc_client_get_event_fd(b->conn) : -1;
}

uint16_t masque_bind_surface_id(const masque_bind_t *b) {
	if (!b) return 0;
	return b->surface_id;
}

/* --- Session setup --- */

int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin) {
	if (!b || !b->conn || !app_name) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, app_name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_u8(&extra, &extra_len, is_admin ? 0x01 : 0x00) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_HELLO, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	int rc = ipc_client_send(b->conn, msg, msg_len);
	free(msg);

	if (rc == 0) {
		b->state = BIND_WAITING_FACE;
		log_debug("bind: HELLO sent, app='%s' admin=%d", app_name, is_admin);
	}
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, bp_name_or_text) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_REGISTER, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	int rc = ipc_client_send(b->conn, msg, msg_len);
	free(msg);

	if (rc == 0) {
		int is_text = bp_name_or_text && strchr(bp_name_or_text, '[');
		if (is_text)
			log_debug("bind: REGISTER sent, blueprint text (%zu bytes)",
			          strlen(bp_name_or_text));
		else
			log_debug("bind: REGISTER sent, bp='%s'",
			          bp_name_or_text ? bp_name_or_text : "(null)");
	}
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

/* --- Callbacks --- */

int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud) {
	if (!b || !name || !fn) return MASQUE_BIND_ERR_CONN;
	if (b->signal_count >= BIND_MAX_SIGNALS) return MASQUE_BIND_ERR_NOMEM;

	bind_signal_entry_t *e = &b->signals[b->signal_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->fn = fn;
	e->ud = ud;
	return 0;
}

int masque_bind_on_var(masque_bind_t *b, const char *name,
                       masque_var_fn fn, void *ud) {
	if (!b || !name || !fn) return MASQUE_BIND_ERR_CONN;
	if (b->var_count >= BIND_MAX_VARS) return MASQUE_BIND_ERR_NOMEM;

	bind_var_entry_t *e = &b->vars[b->var_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->fn = fn;
	e->ud = ud;
	e->is_catchall = 0;
	return 0;
}

int masque_bind_on_var_all(masque_bind_t *b, masque_var_fn fn, void *ud) {
	if (!b || !fn) return MASQUE_BIND_ERR_CONN;
	if (b->var_count >= BIND_MAX_VARS) return MASQUE_BIND_ERR_NOMEM;

	bind_var_entry_t *e = &b->vars[b->var_count++];
	e->name[0] = '\0';
	e->fn = fn;
	e->ud = ud;
	e->is_catchall = 1;
	return 0;
}

int masque_bind_on_face_crashed(masque_bind_t *b,
                                masque_face_crashed_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	b->on_face_crashed = fn;
	b->face_crashed_ud = ud;
	return 0;
}

int masque_bind_on_disconnected(masque_bind_t *b,
                                masque_disconnected_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	b->on_disconnected = fn;
	b->disconnected_ud = ud;
	return 0;
}

int masque_bind_on_ack(masque_bind_t *b, masque_ack_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	b->on_ack = fn;
	b->ack_ud = ud;
	return 0;
}

int masque_bind_on_state(masque_bind_t *b, masque_state_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	b->on_state = fn;
	b->state_ud = ud;
	return 0;
}

/* --- Dispatch --- */

static void dispatch_signal(masque_bind_t *b, const uint8_t *payload,
                            uint16_t payload_len) {
	if (payload_len < 2) return;

	uint16_t name_len = unpack_u16(payload);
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

	log_info("SIGNAL_IN: bind received signal='%s' type=%d val_len=%d", name, type, val_len);

	for (int i = 0; i < b->signal_count; i++) {
		if (strcmp(b->signals[i].name, name) == 0) {
			log_info("SIGNAL_IN: dispatching to handler for '%s'", name);
			b->signals[i].fn(b, name, type, val, val_len,
			                 b->signals[i].ud);
			return;
		}
	}

	log_debug("bind: unhandled signal '%s'", name);
}

static void dispatch_var(masque_bind_t *b, const uint8_t *payload,
                         uint16_t payload_len) {
	if (payload_len < 2) return;

	uint16_t name_len = unpack_u16(payload);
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

	/* Named handler */
	for (int i = 0; i < b->var_count; i++) {
		if (!b->vars[i].is_catchall && strcmp(b->vars[i].name, name) == 0) {
			b->vars[i].fn(b, name, type, val, val_len,
			              b->vars[i].ud);
			return;
		}
	}

	/* Catch-all */
	for (int i = 0; i < b->var_count; i++) {
		if (b->vars[i].is_catchall) {
			b->vars[i].fn(b, name, type, val, val_len,
			              b->vars[i].ud);
			return;
		}
	}
}

/* --- Auto-connect to FACE --- */

static int auto_connect_face(masque_bind_t *b, uint16_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	b->surface_id = surface_id;

	if (payload_len < 2) {
		log_error("bind: OK_SURFACE payload too short: %u", payload_len);
		return MASQUE_BIND_ERR_PROTO;
	}

	uint16_t off = 0;
	if (off + 2 > payload_len) {
		log_error("bind: OK_SURFACE no room for uri_len");
		return MASQUE_BIND_ERR_PROTO;
	}

	uint16_t uri_len = unpack_u16(payload + off);
	off += 2;
	if (off + uri_len > payload_len) {
		log_error("bind: OK_SURFACE uri_len=%u exceeds payload=%u", uri_len, payload_len);
		return MASQUE_BIND_ERR_PROTO;
	}

	char *uri = malloc(uri_len + 1);
	if (!uri) return MASQUE_BIND_ERR_NOMEM;
	memcpy(uri, payload + off, uri_len);
	uri[uri_len] = '\0';

	log_info("bind: OK_SURFACE surface=%u uri='%s'", b->surface_id, uri);

	b->face_conn = ipc_client_connect(uri);
	free(uri);

	if (!b->face_conn) {
		log_error("bind: failed to connect to FACE");
		return MASQUE_BIND_ERR_CONN;
	}

	b->state = BIND_RUNNING;
	log_info("bind: connected to FACE, surface=%u", b->surface_id);
	return 0;
}

/* --- Receive (internal) --- */

static int recv_one(masque_bind_t *b, ipc_client_t *src) {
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
	const uint8_t *payload = p + 3;
	uint16_t payload_len = (uint16_t)(evt->len - 3);

	int result = 0;

	if (src == b->conn) {
		/* Messages from MASQUED */
		switch (msg_type) {
		case MSG_OK_GET_READY:
			if (payload_len >= 4) {
				b->session_id = unpack_u32(payload);
				b->state = BIND_WAITING_READY;
				log_debug("bind: OK_GET_READY, session=%u", b->session_id);
			}
			break;
		case MSG_OK_SURFACE: {
				uint16_t msg_sid = unpack_u16(p + 1);
				result = auto_connect_face(b, msg_sid, payload, payload_len);
				break;
			}
		case MSG_FACE_CRASHED:
			b->state = BIND_DEAD;
			if (b->on_face_crashed)
				b->on_face_crashed(b, b->face_crashed_ud);
			log_warn("bind: FACE disconnected");
			break;
		case MSG_RECONNECT: {
				/* Parse new facade URI */
				uint16_t uri_len = unpack_u16(payload);
				if (uri_len + 2 > payload_len) break;
				char *uri = malloc(uri_len + 1);
				if (!uri) break;
				memcpy(uri, payload + 2, uri_len);
				uri[uri_len] = '\0';

				log_info("bind: MSG_RECONNECT uri='%s'", uri);

				/* Disconnect old face */
				if (b->face_conn) {
					ipc_client_destroy(b->face_conn);
					b->face_conn = NULL;
				}

				/* Connect to new facade */
				b->face_conn = ipc_client_connect(uri);
				free(uri);
				if (!b->face_conn) {
					log_error("bind: RECONNECT failed to connect");
					result = MASQUE_BIND_ERR_CONN;
					break;
				}

				/* Replay var cache */
				var_cache_replay(b);
				log_info("bind: RECONNECT complete");
			}
			break;
		case MSG_CMD_ACK:
			if (b->on_ack && payload_len >= 1) {
				int ok = payload[0];
				const char *msg = "";
				if (payload_len >= 3) {
					uint16_t ml = unpack_u16(payload + 1);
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
				uint16_t msg_len = unpack_u16(payload);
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
			dispatch_signal(b, payload, payload_len);
			break;
		case MSG_FACE_VAR:
			dispatch_var(b, payload, payload_len);
			break;
		default:
			log_debug("bind: unknown FACE msg type %d", msg_type);
			break;
		}
	}

	ipc_event_free(evt);
	return result;
}

/* --- Send (after handoff) --- */

static int send_to_face(masque_bind_t *b, uint8_t msg_type,
                        const char *name, uint8_t type, const void *val) {
	if (!b || !b->face_conn) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	/* name */
	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	/* val_type */
	if (append_u8(&extra, &extra_len, type) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	/* val */
	if (val && type != 0) {
		if (append_value(&extra, &extra_len, type, val) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(msg_type, b->surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	int rc = ipc_client_send(b->face_conn, msg, msg_len);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_send_signal(masque_bind_t *b, const char *name,
                            uint8_t type, const void *val) {
	return send_to_face(b, MSG_FACE_SIGNAL, name, type, val);
}

int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val) {
	var_cache_update(b, name, type, val);
	return send_to_face(b, MSG_FACE_VAR, name, type, val);
}

/* --- Typed convenience wrappers --- */

int masque_bind_send_signal_string(masque_bind_t *b, const char *name, const char *val) {
	return masque_bind_send_signal(b, name, TAG_STRING, val);
}

int masque_bind_send_signal_int(masque_bind_t *b, const char *name, int32_t val) {
	return masque_bind_send_signal(b, name, TAG_INT, &val);
}

int masque_bind_send_signal_float(masque_bind_t *b, const char *name, double val) {
	return masque_bind_send_signal(b, name, TAG_FLOAT, &val);
}

int masque_bind_send_signal_none(masque_bind_t *b, const char *name) {
	return masque_bind_send_signal(b, name, 0, NULL);
}

int masque_bind_send_var_string(masque_bind_t *b, const char *name, const char *val) {
	return masque_bind_send_var(b, name, TAG_STRING, val);
}

int masque_bind_send_var_int(masque_bind_t *b, const char *name, int32_t val) {
	return masque_bind_send_var(b, name, TAG_INT, &val);
}

int masque_bind_send_var_float(masque_bind_t *b, const char *name, double val) {
	return masque_bind_send_var(b, name, TAG_FLOAT, &val);
}

int masque_bind_send_var_bool(masque_bind_t *b, const char *name, int val) {
	uint8_t bv = val ? 1 : 0;
	return masque_bind_send_var(b, name, TAG_BOOL, &bv);
}

/* --- Admin commands --- */

static int send_admin_cmd(masque_bind_t *b, uint8_t msg_type,
                          const void *extra, uint16_t extra_len) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(msg_type, 0, extra, extra_len, &msg_len);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	int rc = ipc_client_send(b->conn, msg, msg_len);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_cmd_add_blueprint(masque_bind_t *b, const char *logic,
                                   const char *name, const char *path) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, path) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_ADD_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_remove_blueprint(masque_bind_t *b, const char *logic,
                                      const char *name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_REMOVE_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_save_blueprint(masque_bind_t *b, const char *logic,
                                    const char *name, const char *text) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, text) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_SAVE_BLUEPRINT, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_add_facade(masque_bind_t *b, const char *id,
                                const char *path, const char *name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, id) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, path) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_ADD_FACADE, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_remove_facade(masque_bind_t *b, const char *id) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, id) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_REMOVE_FACADE, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_set_default_facade(masque_bind_t *b, const char *id) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, id) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_SET_DEFAULT_FACADE, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_set_pref(masque_bind_t *b, const char *facade,
                              const char *key, const char *val) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, key) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, val) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_SET_PREF, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_register_logic(masque_bind_t *b, const char *logic,
                                    const char *bp, const char *facade,
                                    int auto_launch) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, bp) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_u8(&extra, &len, auto_launch ? 1 : 0) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_REGISTER_LOGIC, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_remove_logic(masque_bind_t *b, const char *logic) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, logic) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_REMOVE_LOGIC, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_add_translation(masque_bind_t *b, const char *src_lang,
                                     const char *dst_lang, const char *src,
                                     const char *dst) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, src_lang) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, dst_lang) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, src) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, dst) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_ADD_TRANSLATION, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_set_language(masque_bind_t *b, const char *facade,
                                  const char *lang) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, lang) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_SET_LANGUAGE, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_import_i18n(masque_bind_t *b, const char *identity) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, identity) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_IMPORT_I18N, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_clear_cache(masque_bind_t *b, const char *identity) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, identity) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_CLEAR_CACHE, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_set_font(masque_bind_t *b, const char *type,
                             const char *font_path, const char *font_name) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, type) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, font_path) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (append_str(&extra, &len, font_name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_CMD_SET_FONT, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_query_fonts(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_FONTS, NULL, 0);
}

int masque_bind_cmd_query_blueprints(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_BLUEPRINTS, NULL, 0);
}

int masque_bind_cmd_query_facades(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_FACADES, NULL, 0);
}

int masque_bind_cmd_query_logics(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_LOGICS, NULL, 0);
}

int masque_bind_cmd_query_prefs(masque_bind_t *b, const char *facade) {
	uint32_t len = 0;
	uint8_t *extra = NULL;
	if (append_str(&extra, &len, facade) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	int rc = send_admin_cmd(b, MSG_STATE_PREFS, extra, len);
	free(extra);
	return rc;
}

int masque_bind_cmd_query_languages(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_LANGUAGES, NULL, 0);
}

int masque_bind_cmd_query_translations(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_TRANSLATIONS, NULL, 0);
}

int masque_bind_cmd_refresh(masque_bind_t *b) {
	return send_admin_cmd(b, MSG_STATE_REFRESH, NULL, 0);
}

/* --- Shutdown request (for testing harness) --- */

int masque_bind_send_shutdown(masque_bind_t *b) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_SHUTDOWN, 0, NULL, 0, &msg_len);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	int rc = ipc_client_send(b->conn, msg, msg_len);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

/* --- Event loop --- */

int masque_bind_poll(masque_bind_t *b, int timeout_ms) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	struct pollfd fds[2];
	int nfds = 0;

	fds[nfds].fd = ipc_client_get_event_fd(b->conn);
	fds[nfds].events = POLLIN;
	nfds++;

	if (b->face_conn) {
		fds[nfds].fd = ipc_client_get_event_fd(b->face_conn);
		fds[nfds].events = POLLIN;
		nfds++;
	}

	/* EINTR: poll() returns -1 with errno=4 when a signal is delivered
	 * (SIGTERM/SIGINT, child reaping, X11 events). Without this check the
	 * raw -1 propagates as MASQUE_BIND_ERR_CONN and the app exits.
	 * This has bitten fonzie, countdown, and any app with signal handlers. */
	int n = poll(fds, nfds, timeout_ms);
	if (n < 0) {
		if (errno == EINTR) return 0;
		return MASQUE_BIND_ERR_RECV;
	}
	if (n == 0) return 0;

	int result = 0;

	/* Check POLLHUP/POLLERR in addition to POLLIN.
	 * A hung-up connection has no data but poll() won't signal POLLIN.
	 * Without this, dead connections are never detected — the app spins
	 * forever in poll() returning 0. */
	if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
		int rc = recv_one(b, b->conn);
		if (rc < 0) result = rc;
	}

	if (nfds > 1 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
		int rc = recv_one(b, b->face_conn);
		if (rc < 0) result = rc;
	}

	return result;
}

/* --- Drain --- */

int masque_bind_drain(masque_bind_t *b) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	int count = 0;
	int more = 1;
	while (more) {
		more = 0;

		/* Drain MASQUED */
		struct pollfd pfd = { .fd = ipc_client_get_event_fd(b->conn), .events = POLLIN };
		while (poll(&pfd, 1, 0) > 0) {
			int rc = recv_one(b, b->conn);
			if (rc < 0) return rc;
			count++;
			more = 1;
		}

		/* Drain FACE (after handoff) */
		if (b->face_conn) {
			struct pollfd pfd2 = { .fd = ipc_client_get_event_fd(b->face_conn), .events = POLLIN };
			while (poll(&pfd2, 1, 0) > 0) {
				int rc = recv_one(b, b->face_conn);
				if (rc < 0) return rc;
				count++;
				more = 1;
			}
		}
	}
	return count;
}

/* --- Error --- */

const char *masque_bind_error_string(int err) {
	switch (err) {
	case MASQUE_BIND_ERR_CONN:  return "connection failed";
	case MASQUE_BIND_ERR_SEND:  return "send failed";
	case MASQUE_BIND_ERR_RECV:  return "recv failed";
	case MASQUE_BIND_ERR_PROTO: return "protocol error";
	case MASQUE_BIND_ERR_NOMEM: return "out of memory";
	default:                    return "unknown error";
	}
}
