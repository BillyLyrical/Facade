/* bind.c */
/* App-facing library — core API: connect, send, callbacks, event loop */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <errno.h>

/* --- Pack/unpack --- */

void bind_pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

uint16_t bind_unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

uint32_t bind_unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

/* --- Value packing --- */

size_t bind_value_size(uint8_t type, const void *val) {
	switch (type) {
	case TAG_INT:    return 8;
	case TAG_FLOAT:  return 8;
	case TAG_BOOL:   return 1;
	case TAG_STRING: return val ? strlen((const char *)val) + 1 : 1;
	default: return 0;
	}
}

void bind_pack_value(uint8_t *buf, uint8_t type, const void *val) {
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

uint8_t *bind_build_msg(uint8_t msg_type, uint16_t surface_id,
                        const void *extra, uint16_t extra_len,
                        uint32_t *out_len) {
	uint32_t len = 1 + 2 + extra_len;
	uint8_t *buf = malloc(len);
	if (!buf) { *out_len = 0; return NULL; }
	buf[0] = msg_type;
	bind_pack_u16(buf + 1, surface_id);
	if (extra && extra_len > 0)
		memcpy(buf + 3, extra, extra_len);
	*out_len = len;
	return buf;
}

int bind_append_str(uint8_t **buf, uint32_t *len, const char *s) {
	uint16_t slen = s ? (uint16_t)strlen(s) : 0;
	uint8_t *tmp = realloc(*buf, *len + 2 + slen);
	if (!tmp) return -1;
	bind_pack_u16(tmp + *len, slen);
	if (slen > 0)
		memcpy(tmp + *len + 2, s, slen);
	*buf = tmp;
	*len += 2 + slen;
	return 0;
}

int bind_append_u8(uint8_t **buf, uint32_t *len, uint8_t val) {
	uint8_t *tmp = realloc(*buf, *len + 1);
	if (!tmp) return -1;
	tmp[*len] = val;
	*buf = tmp;
	(*len)++;
	return 0;
}

int bind_append_value(uint8_t **buf, uint32_t *len,
                      uint8_t type, const void *val) {
	size_t vlen = bind_value_size(type, val);
	if (vlen == 0) return -1;
	uint8_t *tmp = realloc(*buf, *len + vlen);
	if (!tmp) return -1;
	bind_pack_value(tmp + *len, type, val);
	*buf = tmp;
	*len += vlen;
	return 0;
}

/* --- Var cache --- */

void bind_var_cache_update(masque_bind_t *b, const char *name,
                           uint8_t type, const void *val) {
	if (!b || !name) return;

	for (int i = 0; i < b->var_cache_count; i++) {
		if (strcmp(b->var_cache[i].name, name) == 0) {
			free(b->var_cache[i].val);
			b->var_cache[i].type = type;
			size_t vlen = bind_value_size(type, val);
			b->var_cache[i].val = vlen > 0 ? malloc(vlen) : NULL;
			if (b->var_cache[i].val && val)
				bind_pack_value(b->var_cache[i].val, type, val);
			b->var_cache[i].val_len = (uint16_t)vlen;
			return;
		}
	}

	if (b->var_cache_count >= BIND_VAR_CACHE) return;
	var_cache_entry_t *e = &b->var_cache[b->var_cache_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->type = type;
	size_t vlen = bind_value_size(type, val);
	e->val = vlen > 0 ? malloc(vlen) : NULL;
	if (e->val && val)
		bind_pack_value(e->val, type, val);
	e->val_len = (uint16_t)vlen;
}

void bind_var_cache_free(masque_bind_t *b) {
	if (!b) return;
	for (int i = 0; i < b->var_cache_count; i++)
		free(b->var_cache[i].val);
	b->var_cache_count = 0;
}

void bind_var_cache_replay(masque_bind_t *b) {
	if (!b || !b->face_conn) return;
	log_info("bind: replaying %d cached vars", b->var_cache_count);
	for (int i = 0; i < b->var_cache_count; i++) {
		var_cache_entry_t *e = &b->var_cache[i];
		bind_send_to_face(b, MSG_FACE_VAR, e->name, e->type, e->val);
	}
}

/* --- Connection --- */

masque_bind_t *masque_bind_connect(const char *masqued_uri) {
	if (!masqued_uri) return NULL;

	masque_bind_t *b = calloc(1, sizeof(*b));
	if (!b) return NULL;

	pthread_mutex_init(&b->send_lock, NULL);
	pthread_mutex_init(&b->recv_lock, NULL);

	b->conn = ipc_client_connect(masqued_uri);
	if (!b->conn) {
		pthread_mutex_destroy(&b->send_lock);
		pthread_mutex_destroy(&b->recv_lock);
		free(b);
		return NULL;
	}

	b->state = BIND_CONNECTING;
	log_info("bind: connected to %s", masqued_uri);
	return b;
}

void masque_bind_disconnect(masque_bind_t *b) {
	if (!b) return;
	bind_var_cache_free(b);
	if (b->face_conn) ipc_client_destroy(b->face_conn);
	if (b->conn) ipc_client_destroy(b->conn);
	pthread_mutex_destroy(&b->send_lock);
	pthread_mutex_destroy(&b->recv_lock);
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

	if (bind_append_str(&extra, &extra_len, app_name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_u8(&extra, &extra_len, is_admin ? 0x01 : 0x00) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(MSG_HELLO, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);

	if (rc == 0) {
		pthread_mutex_lock(&b->recv_lock);
		b->state = BIND_WAITING_FACE;
		pthread_mutex_unlock(&b->recv_lock);
		log_debug("bind: HELLO sent, app='%s' admin=%d", app_name, is_admin);
	}
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (bind_append_str(&extra, &extra_len, bp_name_or_text) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(MSG_REGISTER, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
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

int masque_bind_close_surface(masque_bind_t *b, uint16_t surface_id) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(MSG_CLOSE_SURFACE, surface_id, NULL, 0, &msg_len);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

/* --- Callbacks --- */

int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud) {
	if (!b || !name || !fn) return MASQUE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->recv_lock);
	if (b->signal_count >= BIND_MAX_SIGNALS) {
		pthread_mutex_unlock(&b->recv_lock);
		return MASQUE_BIND_ERR_NOMEM;
	}

	bind_signal_entry_t *e = &b->signals[b->signal_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->fn = fn;
	e->ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int masque_bind_on_var(masque_bind_t *b, const char *name,
                       masque_var_fn fn, void *ud) {
	if (!b || !name || !fn) return MASQUE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->recv_lock);
	if (b->var_count >= BIND_MAX_VARS) {
		pthread_mutex_unlock(&b->recv_lock);
		return MASQUE_BIND_ERR_NOMEM;
	}

	bind_var_entry_t *e = &b->vars[b->var_count++];
	strncpy(e->name, name, sizeof(e->name) - 1);
	e->name[sizeof(e->name) - 1] = '\0';
	e->fn = fn;
	e->ud = ud;
	e->is_catchall = 0;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int masque_bind_on_var_all(masque_bind_t *b, masque_var_fn fn, void *ud) {
	if (!b || !fn) return MASQUE_BIND_ERR_CONN;

	pthread_mutex_lock(&b->recv_lock);
	if (b->var_count >= BIND_MAX_VARS) {
		pthread_mutex_unlock(&b->recv_lock);
		return MASQUE_BIND_ERR_NOMEM;
	}

	bind_var_entry_t *e = &b->vars[b->var_count++];
	e->name[0] = '\0';
	e->fn = fn;
	e->ud = ud;
	e->is_catchall = 1;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int masque_bind_on_face_crashed(masque_bind_t *b,
                                masque_face_crashed_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_face_crashed = fn;
	b->face_crashed_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int masque_bind_on_disconnected(masque_bind_t *b,
                                masque_disconnected_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_disconnected = fn;
	b->disconnected_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int masque_bind_on_ack(masque_bind_t *b, masque_ack_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_ack = fn;
	b->ack_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

int masque_bind_on_state(masque_bind_t *b, masque_state_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_state = fn;
	b->state_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}

/* --- Send (after handoff) --- */

int bind_send_to_face(masque_bind_t *b, uint8_t msg_type,
                      const char *name, uint8_t type, const void *val) {
	if (!b || !b->face_conn) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (bind_append_str(&extra, &extra_len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (bind_append_u8(&extra, &extra_len, type) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	if (val && type != 0) {
		if (bind_append_value(&extra, &extra_len, type, val) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(msg_type, b->surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->face_conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_send_signal(masque_bind_t *b, const char *name,
                            uint8_t type, const void *val) {
	return bind_send_to_face(b, MSG_FACE_SIGNAL, name, type, val);
}

int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val) {
	bind_var_cache_update(b, name, type, val);
	return bind_send_to_face(b, MSG_FACE_VAR, name, type, val);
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

/* --- Shutdown request (for testing harness) --- */

int masque_bind_send_shutdown(masque_bind_t *b) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(MSG_SHUTDOWN, 0, NULL, 0, &msg_len);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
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

	int n = poll(fds, nfds, timeout_ms);
	if (n < 0) {
		if (errno == EINTR) return 0;
		return MASQUE_BIND_ERR_RECV;
	}
	if (n == 0) return 0;

	int result = 0;

	/* recv_lock protects dispatch and state changes */
	pthread_mutex_lock(&b->recv_lock);

	if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
		int rc = bind_recv_one(b, b->conn);
		if (rc < 0) result = rc;
	}

	if (nfds > 1 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
		int rc = bind_recv_one(b, b->face_conn);
		if (rc < 0) result = rc;
	}

	pthread_mutex_unlock(&b->recv_lock);
	return result;
}

/* --- Drain --- */

int masque_bind_drain(masque_bind_t *b) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	int count = 0;
	int more = 1;

	pthread_mutex_lock(&b->recv_lock);

	while (more) {
		more = 0;

		struct pollfd pfd = { .fd = ipc_client_get_event_fd(b->conn), .events = POLLIN };
		while (poll(&pfd, 1, 0) > 0) {
			int rc = bind_recv_one(b, b->conn);
			if (rc < 0) { pthread_mutex_unlock(&b->recv_lock); return rc; }
			count++;
			more = 1;
		}

		if (b->face_conn) {
			struct pollfd pfd2 = { .fd = ipc_client_get_event_fd(b->face_conn), .events = POLLIN };
			while (poll(&pfd2, 1, 0) > 0) {
				int rc = bind_recv_one(b, b->face_conn);
				if (rc < 0) { pthread_mutex_unlock(&b->recv_lock); return rc; }
				count++;
				more = 1;
			}
		}
	}

	pthread_mutex_unlock(&b->recv_lock);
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
