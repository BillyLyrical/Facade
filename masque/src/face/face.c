/* face.c */
/* Core: connect, poll, drain, surface mgmt, send, binding table */

#define _POSIX_C_SOURCE 200809L
#include "face_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <poll.h>

/* --- Pack helpers --- */

static void pack_u32(uint8_t *buf, uint32_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
	buf[2] = (uint8_t)((val >> 16) & 0xFF);
	buf[3] = (uint8_t)((val >> 24) & 0xFF);
}

static void pack_i16(uint8_t *buf, int16_t val) {
	pack_u16(buf, (uint16_t)val);
}

static void pack_i32(uint8_t *buf, int32_t val) {
	pack_u32(buf, (uint32_t)val);
}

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

static uint8_t *build_msg(uint8_t type, uint8_t sub, int32_t session,
                          int16_t surface, uint8_t flags,
                          int32_t seq, int16_t corr_id,
                          const void *extra, uint16_t extra_len,
                          uint32_t *out_len) {
	uint32_t len = WIRE_HEADER_SIZE + extra_len;
	uint8_t *buf = malloc(len);
	if (!buf) { *out_len = 0; return NULL; }
	buf[0] = type;
	pack_i32(buf + 1, session);
	pack_i16(buf + 5, surface);
	buf[7] = sub;
	buf[8] = flags;
	pack_i32(buf + 9, seq);
	pack_i16(buf + 13, corr_id);
	if (extra && extra_len > 0)
		memcpy(buf + WIRE_HEADER_SIZE, extra, extra_len);
	*out_len = len;
	return buf;
}

/* --- Connection --- */

masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id) {
	if (!masqued_uri) return NULL;

	masque_face_conn_t *f = calloc(1, sizeof(*f));
	if (!f) return NULL;

	f->conn = ipc_client_connect(masqued_uri);
	if (!f->conn) { free(f); return NULL; }

	f->session_id = session_id;
	pthread_mutex_init(&f->send_lock, NULL);
	pthread_mutex_init(&f->recv_lock, NULL);

	for (uint32_t i = 0; i < FACE_SURFACE_HASH_SIZE; i++)
		f->surface_hash[i] = NULL;

	log_info("face: connected to %s, session=%u", masqued_uri, session_id);
	return f;
}

void masque_face_disconnect(masque_face_conn_t *f) {
	if (!f) return;
	if (f->app_srv) ipc_server_destroy(f->app_srv);
	if (f->conn) ipc_client_destroy(f->conn);
	pthread_mutex_destroy(&f->send_lock);
	pthread_mutex_destroy(&f->recv_lock);
	free(f->listen_uri);
	free(f->cap_widgets);
	free(f->cap_props);
	free(f);
	log_info("face: disconnected");
}

int masque_face_fd(const masque_face_conn_t *f) {
	return f && f->conn ? ipc_client_get_event_fd(f->conn) : -1;
}

/* --- Lifecycle --- */

int masque_face_hello(masque_face_conn_t *f, const char *listen_uri) {
	if (!f || !f->conn || !listen_uri) return MASQUE_FACE_ERR_CONN;

	/* Create app listener */
	f->app_srv = ipc_server_init(listen_uri, 0);
	if (!f->app_srv) return MASQUE_FACE_ERR_CONN;

	f->listen_uri = strdup(listen_uri);

	/* Send FACE_HELLO: session_id + URI */
	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	uint8_t *tmp = malloc(4);
	if (!tmp) return MASQUE_FACE_ERR_NOMEM;
	pack_u32(tmp, f->session_id);
	extra = tmp;
	extra_len = 4;

	if (append_str(&extra, &extra_len, listen_uri) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }

	/* Append style dialect priorities */
	if (append_u8(&extra, &extra_len, f->style_dialect_count) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	for (uint8_t i = 0; i < f->style_dialect_count; i++) {
		if (append_u8(&extra, &extra_len, f->style_dialects[i]) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_FACE, SUB_FACE_HELLO, 0, 0, 0, 0, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	if (rc == 0)
		log_info("face: FACE_HELLO sent, uri='%s'", listen_uri);
	return rc == 0 ? 0 : MASQUE_FACE_ERR_SEND;
}

int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id) {
	if (!f || !f->conn) return MASQUE_FACE_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_FACE, SUB_FACE_READY, 0, (int16_t)surface_id, 0, 0, 0, NULL, 0, &msg_len);
	if (!msg) return MASQUE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_FACE_ERR_SEND;
}

int masque_face_close(masque_face_conn_t *f, uint16_t surface_id) {
	if (!f || !f->conn) return MASQUE_FACE_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(CMD_SURFACE, SUB_CLOSE, 0, (int16_t)surface_id, 0, 0, 0, NULL, 0, &msg_len);
	if (!msg) return MASQUE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_FACE_ERR_SEND;
}

/* --- Capabilities --- */

int masque_face_set_capabilities(masque_face_conn_t *f,
                                   const uint32_t *widgets, uint32_t widget_count,
                                   const uint32_t *props, uint32_t prop_count) {
	if (!f) return MASQUE_FACE_ERR_CONN;

	pthread_mutex_lock(&f->send_lock);
	free(f->cap_widgets);
	free(f->cap_props);

	f->cap_widget_count = widget_count;
	f->cap_widgets = widget_count > 0 ? malloc(widget_count * sizeof(uint32_t)) : NULL;
	if (widget_count > 0 && !f->cap_widgets) { pthread_mutex_unlock(&f->send_lock); return MASQUE_FACE_ERR_NOMEM; }
	if (f->cap_widgets) memcpy(f->cap_widgets, widgets, widget_count * sizeof(uint32_t));

	f->cap_prop_count = prop_count;
	f->cap_props = prop_count > 0 ? malloc(prop_count * sizeof(uint32_t)) : NULL;
	if (prop_count > 0 && !f->cap_props) { pthread_mutex_unlock(&f->send_lock); return MASQUE_FACE_ERR_NOMEM; }
	if (f->cap_props) memcpy(f->cap_props, props, prop_count * sizeof(uint32_t));
	pthread_mutex_unlock(&f->send_lock);

	return 0;
}

/* --- Style dialect priorities --- */

int masque_face_set_style_dialects(masque_face_conn_t *f,
                                   const uint8_t *dialects, uint8_t count) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	if (count > STYLE_DIALECT_COUNT) count = STYLE_DIALECT_COUNT;

	f->style_dialect_count = count;
	for (uint8_t i = 0; i < count; i++)
		f->style_dialects[i] = dialects[i];

	return 0;
}

/* --- Surface info --- */

void *masque_face_surface_data(const masque_face_conn_t *f, uint16_t surface_id) {
	if (!f) return NULL;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_surface_t *s = face_surface_lookup((masque_face_conn_t *)f, surface_id);
	void *ud = s ? s->user_data : NULL;
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return ud;
}

int masque_face_surface_active(const masque_face_conn_t *f, uint16_t surface_id) {
	if (!f) return 0;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_surface_t *s = face_surface_lookup((masque_face_conn_t *)f, surface_id);
	int active = s ? s->active : 0;
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return active;
}

/* --- Callbacks --- */

int masque_face_on_widget(masque_face_conn_t *f, face_widget_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_widget = fn;
	f->widget_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_prop(masque_face_conn_t *f, face_prop_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_prop = fn;
	f->prop_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_bind(masque_face_conn_t *f, face_bind_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_bind = fn;
	f->bind_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_done(masque_face_conn_t *f, face_done_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_done = fn;
	f->done_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_var(masque_face_conn_t *f, face_var_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_var = fn;
	f->var_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_signal(masque_face_conn_t *f, face_signal_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_signal = fn;
	f->signal_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_set_log(masque_face_conn_t *f, face_log_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_log = fn;
	f->log_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_config(masque_face_conn_t *f, face_config_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_config = fn;
	f->config_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_close(masque_face_conn_t *f, face_close_fn fn, void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_close = fn;
	f->close_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_on_close_ack(masque_face_conn_t *f,
                              void (*fn)(uint16_t surface_id, void *ud), void *ud) {
	if (!f) return MASQUE_FACE_ERR_CONN;
	pthread_mutex_lock(&f->recv_lock);
	f->on_close_ack = fn;
	f->close_ack_ud = ud;
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

/* --- Send --- */

static int send_to_masqued(masque_face_conn_t *f, uint8_t type, uint8_t sub,
                            uint16_t surface_id, const char *name,
                            uint8_t val_type, const void *val) {
	if (!f || !f->conn) return MASQUE_FACE_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	if (append_u8(&extra, &extra_len, val_type) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	if (val && val_type != 0) {
		if (append_value(&extra, &extra_len, val_type, val) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(type, sub, 0, (int16_t)surface_id, 0, 0, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int rc = ipc_client_send(f->conn, msg, msg_len);
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_FACE_ERR_SEND;
}

static int send_to_apps(masque_face_conn_t *f, uint8_t type, uint8_t sub,
                         uint16_t surface_id, const char *name,
                         uint8_t val_type, const void *val) {
	if (!f || !f->app_srv || f->app_count == 0) {
		log_info("SEND_TO_APPS: no apps connected (srv=%p count=%d)",
		         (void*)f, f ? f->app_count : 0);
		return MASQUE_FACE_ERR_CONN;
	}

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	if (append_u8(&extra, &extra_len, val_type) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	if (val && val_type != 0) {
		if (append_value(&extra, &extra_len, val_type, val) < 0) { free(extra); return MASQUE_FACE_ERR_NOMEM; }
	}

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(type, sub, 0, (int16_t)surface_id, 0, 0, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_FACE_ERR_NOMEM;

	pthread_mutex_lock(&f->send_lock);
	int last_rc = MASQUE_FACE_ERR_CONN;
	for (int i = 0; i < f->app_count; i++) {
		int rc = ipc_server_send(f->app_srv, f->app_handles[i], msg, msg_len);
		if (rc == 0) last_rc = 0;
	}
	pthread_mutex_unlock(&f->send_lock);
	free(msg);
	return last_rc;
}

int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                         const char *name, uint8_t type, const void *val) {
	return send_to_apps(f, CMD_FACE, SUB_FACE_VAR, surface_id, name, type, val);
}

int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                             const char *name, uint8_t type, const void *val) {
	log_info("SIGNAL_OUT: face sending signal='%s' type=%d to %d apps", name, type, f ? f->app_count : 0);
	return send_to_apps(f, CMD_FACE, SUB_FACE_SIGNAL, surface_id, name, type, val);
}

int masque_face_send_var_string(masque_face_conn_t *f, uint16_t surface_id,
                                const char *name, const char *val) {
	return masque_face_send_var(f, surface_id, name, TAG_STRING, val);
}

int masque_face_send_var_int(masque_face_conn_t *f, uint16_t surface_id,
                             const char *name, int32_t val) {
	return masque_face_send_var(f, surface_id, name, TAG_INT, &val);
}

int masque_face_send_var_float(masque_face_conn_t *f, uint16_t surface_id,
                               const char *name, double val) {
	return masque_face_send_var(f, surface_id, name, TAG_FLOAT, &val);
}

int masque_face_send_var_bool(masque_face_conn_t *f, uint16_t surface_id,
                              const char *name, int val) {
	uint8_t bv = val ? 1 : 0;
	return masque_face_send_var(f, surface_id, name, TAG_BOOL, &bv);
}

int masque_face_send_signal_string(masque_face_conn_t *f, uint16_t surface_id,
                                   const char *name, const char *val) {
	return masque_face_send_signal(f, surface_id, name, TAG_STRING, val);
}

int masque_face_send_signal_int(masque_face_conn_t *f, uint16_t surface_id,
                                const char *name, int32_t val) {
	return masque_face_send_signal(f, surface_id, name, TAG_INT, &val);
}

int masque_face_send_signal_none(masque_face_conn_t *f, uint16_t surface_id,
                                 const char *name) {
	return masque_face_send_signal(f, surface_id, name, 0, NULL);
}

/* --- App connections --- */

int masque_face_accept_app(masque_face_conn_t *f) {
	if (!f || !f->app_srv) return -1;

	pthread_mutex_lock(&f->recv_lock);
	ipc_event_t *evt = ipc_server_read_event(f->app_srv);
	if (!evt) { pthread_mutex_unlock(&f->recv_lock); return 0; }

	if (evt->type == IPC_EVENT_CONNECT) {
		int handle = evt->client_handle;
		ipc_event_free(evt);
		pthread_mutex_unlock(&f->recv_lock);
		return handle;
	}

	ipc_event_free(evt);
	pthread_mutex_unlock(&f->recv_lock);
	return 0;
}

int masque_face_app_fd(masque_face_conn_t *f) {
	if (!f || !f->app_srv) return -1;
	/* TODO: map idx to client handle, return fd */
	return -1;
}

/* --- Event loop --- */

int masque_face_poll(masque_face_conn_t *f, int timeout_ms) {
	if (!f || !f->conn) return MASQUE_FACE_ERR_CONN;

	struct pollfd fds[2];
	int nfds = 0;

	fds[nfds].fd = ipc_client_get_event_fd(f->conn);
	fds[nfds].events = POLLIN;
	nfds++;

	if (f->app_srv) {
		fds[nfds].fd = ipc_server_get_event_fd(f->app_srv);
		fds[nfds].events = POLLIN;
		nfds++;
	}

	int n = poll(fds, nfds, timeout_ms);
	if (n <= 0) return n;

	pthread_mutex_lock(&f->recv_lock);
	int count = drain_cmd(f);
	if (count >= 0) {
		int m = drain_data(f);
		if (m >= 0) count += m;
	}
	pthread_mutex_unlock(&f->recv_lock);
	return count;
}

int masque_face_drain(masque_face_conn_t *f) {
	if (!f) return MASQUE_FACE_ERR_CONN;

	pthread_mutex_lock(&f->recv_lock);
	int count = 0;
	int more = 1;
	while (more) {
		more = 0;
		int n = drain_cmd(f);
		if (n < 0) { pthread_mutex_unlock(&f->recv_lock); return n; }
		count += n;
		int m = drain_data(f);
		if (m < 0) { pthread_mutex_unlock(&f->recv_lock); return m; }
		count += m;
		if (n > 0 || m > 0) more = 1;
	}
	pthread_mutex_unlock(&f->recv_lock);
	return count;
}

/* --- Binding introspection --- */

uint32_t face_binding_count(const masque_face_conn_t *f, uint16_t surface_id) {
	if (!f) return 0;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_surface_t *s = face_surface_lookup((masque_face_conn_t *)f, surface_id);
	uint32_t count = s ? s->binding_count : 0;
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return count;
}

face_binding_t *face_binding_at(const masque_face_conn_t *f, uint16_t surface_id, uint32_t idx) {
	if (!f) return NULL;
	pthread_mutex_lock((pthread_mutex_t *)&f->recv_lock);
	face_surface_t *s = face_surface_lookup((masque_face_conn_t *)f, surface_id);
	face_binding_t *b = (s && idx < s->binding_count) ? &s->bindings[idx] : NULL;
	pthread_mutex_unlock((pthread_mutex_t *)&f->recv_lock);
	return b;
}

const char *face_binding_var_name(const face_binding_t *b) {
	return b ? b->var_name : NULL;
}

uint32_t face_binding_node_id(const face_binding_t *b) {
	return b ? b->node_id : 0;
}

int32_t face_binding_prop_key(const face_binding_t *b) {
	return b ? b->prop_key : 0;
}

uint8_t face_binding_val_type(const face_binding_t *b) {
	return b ? b->val_type : 0;
}

int face_binding_has_default(const face_binding_t *b) {
	return b ? b->has_default : 0;
}

const void *face_binding_default(const face_binding_t *b) {
	if (!b || !b->has_default) return NULL;
	if (b->val_type == (uint8_t)TAG_BIND_STRING)
		return b->default_str;
	return &b->default_val;
}

/* --- Error --- */

const char *masque_face_error_string(int err) {
	switch (err) {
	case MASQUE_FACE_ERR_CONN:   return "connection failed";
	case MASQUE_FACE_ERR_SEND:   return "send failed";
	case MASQUE_FACE_ERR_RECV:   return "recv failed";
	case MASQUE_FACE_ERR_PROTO:  return "protocol error";
	case MASQUE_FACE_ERR_NOMEM:  return "out of memory";
	case MASQUE_FACE_ERR_TREE:   return "tree parse error";
	default:                     return "unknown error";
	}
}
