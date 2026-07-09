/* face.c */
/* Facade-facing library — connects to MASQUED via FACE socket */

#define _POSIX_C_SOURCE 200809L
#include "face.h"
#include "../com/ipc.h"
#include "../com/ipc_client.h"
#include "../com/ipc_server.h"
#include "../masqued/masqued.h"
#include <stdlib.h>
#include <string.h>
#include <poll.h>

/* Pack/unpack */

static void pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

static void pack_u32(uint8_t *buf, uint32_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
	buf[2] = (uint8_t)((val >> 16) & 0xFF);
	buf[3] = (uint8_t)((val >> 24) & 0xFF);
}

static uint16_t unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

/* --- Face struct --- */

struct masque_face_client {
	ipc_client_t  *conn;         /* connection to masqued FACE socket */
	ipc_server_t  *app_srv;      /* accepts app connections after handoff */
	uint32_t       session_id;
	char          *listen_uri;
};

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

/* --- Connection --- */

masque_face_conn_t *masque_face_connect(const char *masqued_uri, uint32_t session_id) {
	if (!masqued_uri) return NULL;

	masque_face_conn_t *f = calloc(1, sizeof(*f));
	if (!f) return NULL;

	f->conn = ipc_client_connect(masqued_uri);
	if (!f->conn) {
		free(f);
		return NULL;
	}

	f->session_id = session_id;
	return f;
}

void masque_face_disconnect(masque_face_conn_t *f) {
	if (!f) return;
	if (f->app_srv) ipc_server_destroy(f->app_srv);
	if (f->conn) ipc_client_destroy(f->conn);
	free(f->listen_uri);
	free(f);
}

int masque_face_fd(const masque_face_conn_t *f) {
	return f && f->conn ? ipc_client_get_event_fd(f->conn) : -1;
}

/* --- Lifecycle --- */

int masque_face_hello(masque_face_conn_t *f, const char *listen_uri) {
	if (!f || !f->conn || !listen_uri) return -1;

	/* Create app listener server */
	f->app_srv = ipc_server_init(listen_uri, 0);
	if (!f->app_srv) return -1;

	f->listen_uri = strdup(listen_uri);

	/* Send FACE_HELLO: session_id + URI */
	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	uint8_t *tmp = malloc(4);
	if (!tmp) { free(extra); return -1; }
	pack_u32(tmp, f->session_id);
	extra = tmp;
	extra_len = 4;

	if (append_str(&extra, &extra_len, listen_uri) < 0) { free(extra); return -1; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_HELLO, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(f->conn, msg, msg_len);
	free(msg);
	return rc;
}

int masque_face_ready(masque_face_conn_t *f, uint16_t surface_id) {
	if (!f || !f->conn) return -1;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_READY, surface_id, NULL, 0, &msg_len);
	if (!msg) return -1;

	int rc = ipc_client_send(f->conn, msg, msg_len);
	free(msg);
	return rc;
}

int masque_face_close(masque_face_conn_t *f, uint16_t surface_id) {
	if (!f || !f->conn) return -1;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_CLOSE_SURFACE, surface_id, NULL, 0, &msg_len);
	if (!msg) return -1;

	int rc = ipc_client_send(f->conn, msg, msg_len);
	free(msg);
	return rc;
}

/* --- Send to app (via masqued relay or direct) --- */

int masque_face_send_signal(masque_face_conn_t *f, uint16_t surface_id,
                            const char *name, uint8_t val_type, const void *val) {
	(void)val_type; (void)val;
	if (!f || !f->conn) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return -1; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_SIGNAL, surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(f->conn, msg, msg_len);
	free(msg);
	return rc;
}

int masque_face_send_var(masque_face_conn_t *f, uint16_t surface_id,
                         const char *name, uint8_t val_type, const void *val) {
	(void)val_type; (void)val;
	if (!f || !f->conn) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return -1; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_VAR, surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(f->conn, msg, msg_len);
	free(msg);
	return rc;
}

int masque_face_send_log(masque_face_conn_t *f, int level, const char *msg_text) {
	if (!f || !f->conn || !msg_text) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	/* level byte */
	uint8_t *tmp = malloc(1);
	if (!tmp) return -1;
	tmp[0] = (uint8_t)level;
	extra = tmp;
	extra_len = 1;

	if (append_str(&extra, &extra_len, msg_text) < 0) { free(extra); return -1; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_LOG, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(f->conn, msg, msg_len);
	free(msg);
	return rc;
}

/* --- Receive --- */

int masque_face_recv(masque_face_conn_t *f, uint8_t *out_type,
                     uint16_t *out_surface_id,
                     uint8_t **out_payload, uint16_t *out_payload_len) {
	if (!f || !f->conn) return -1;

	ipc_event_t *evt = ipc_client_read_event(f->conn);
	if (!evt) return 0;

	if (evt->type == IPC_EVENT_DISCONNECT) {
		ipc_event_free(evt);
		return -1;
	}

	if (evt->type != IPC_EVENT_MSG || evt->len < 3) {
		ipc_event_free(evt);
		return 0;
	}

	const uint8_t *p = (const uint8_t *)evt->data;
	*out_type = p[0];
	*out_surface_id = unpack_u16(p + 1);
	*out_payload_len = (uint16_t)(evt->len - 3);

	if (*out_payload_len > 0) {
		*out_payload = malloc(*out_payload_len);
		if (*out_payload)
			memcpy(*out_payload, p + 3, *out_payload_len);
		else
			*out_payload_len = 0;
	} else {
		*out_payload = NULL;
	}

	ipc_event_free(evt);
	return 1;
}

/* --- App connections --- */

int masque_face_accept_app(masque_face_conn_t *f) {
	if (!f || !f->app_srv) return -1;

	/* Non-blocking check for new connections */
	ipc_event_t *evt = ipc_server_read_event(f->app_srv);
	if (!evt) return 0;

	if (evt->type == IPC_EVENT_CONNECT) {
		int handle = evt->client_handle;
		ipc_event_free(evt);
		return handle;
	}

	ipc_event_free(evt);
	return 0;
}

int masque_face_app_fd(masque_face_conn_t *f, int idx) {
	if (!f || !f->app_srv) return -1;
	(void)idx;
	/* TODO: map idx to client handle, return fd */
	return -1;
}

/* --- Event loop --- */

int masque_face_poll(masque_face_conn_t *f, int timeout_ms) {
	if (!f || !f->conn) return -1;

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

	return poll(fds, nfds, timeout_ms);
}
