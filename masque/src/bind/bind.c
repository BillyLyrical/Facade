/* bind.c */
/* App-facing library — connects to MASQUED via BIND socket */

#define _POSIX_C_SOURCE 200809L
#include "bind.h"
#include "../com/ipc.h"
#include "../com/ipc_client.h"
#include "../masqued/masqued.h"
#include <stdlib.h>
#include <string.h>
#include <poll.h>

/* Pack/unpack (same as masqued) */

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

/* --- Bind struct --- */

struct masque_bind {
	ipc_client_t  *conn;         /* connection to masqued BIND socket */
	ipc_client_t  *face_conn;    /* connection to FACE (after handoff) */
	uint32_t       session_id;
	uint16_t       surface_id;
};

/* --- Message builder --- */

static uint8_t *build_msg(uint8_t msg_type, uint16_t surface_id,
                           const void *extra, uint16_t extra_len,
                           uint32_t *out_len) {
	uint32_t len = 1 + 2 + extra_len; /* type + surface_id + extra */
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

masque_bind_t *masque_bind_connect(const char *masqued_uri) {
	if (!masqued_uri) return NULL;

	masque_bind_t *b = calloc(1, sizeof(*b));
	if (!b) return NULL;

	b->conn = ipc_client_connect(masqued_uri);
	if (!b->conn) {
		free(b);
		return NULL;
	}

	return b;
}

void masque_bind_disconnect(masque_bind_t *b) {
	if (!b) return;
	if (b->face_conn) ipc_client_destroy(b->face_conn);
	if (b->conn) ipc_client_destroy(b->conn);
	free(b);
}

int masque_bind_fd(const masque_bind_t *b) {
	return b && b->conn ? ipc_client_get_event_fd(b->conn) : -1;
}

/* --- Session setup --- */

int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin) {
	if (!b || !b->conn || !app_name) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	/* name */
	if (append_str(&extra, &extra_len, app_name) < 0) { free(extra); return -1; }

	/* flags */
	uint8_t *tmp = realloc(extra, extra_len + 1);
	if (!tmp) { free(extra); return -1; }
	tmp[extra_len] = is_admin ? 0x01 : 0x00;
	extra = tmp;
	extra_len++;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_HELLO, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(b->conn, msg, msg_len);
	free(msg);
	return rc;
}

int masque_bind_register(masque_bind_t *b, const char *bp_name_or_text,
                         const char *facade_pref) {
	if (!b || !b->conn) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (append_str(&extra, &extra_len, bp_name_or_text) < 0) { free(extra); return -1; }
	if (append_str(&extra, &extra_len, facade_pref) < 0) { free(extra); return -1; }

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_REGISTER, 0, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(b->conn, msg, msg_len);
	free(msg);
	return rc;
}

/* --- After handoff --- */

int masque_bind_send_signal(masque_bind_t *b, const char *name,
                            uint8_t val_type, const void *val) {
	if (!b || !b->face_conn) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	/* surface_id */
	uint8_t *tmp = realloc(extra, extra_len + 2);
	if (!tmp) { free(extra); return -1; }
	pack_u16(tmp + extra_len, b->surface_id);
	extra = tmp;
	extra_len += 2;

	/* name */
	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return -1; }

	/* val_type + val (simplified: just type for now) */
	tmp = realloc(extra, extra_len + 1);
	if (!tmp) { free(extra); return -1; }
	tmp[extra_len] = val_type;
	extra = tmp;
	extra_len++;

	/* TODO: pack actual val based on val_type */

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_SIGNAL_SEND, b->surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(b->face_conn, msg, msg_len);
	free(msg);
	return rc;
}

int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t val_type, const void *val) {
	if (!b || !b->face_conn) return -1;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	/* surface_id */
	uint8_t *tmp = realloc(extra, extra_len + 2);
	if (!tmp) { free(extra); return -1; }
	pack_u16(tmp + extra_len, b->surface_id);
	extra = tmp;
	extra_len += 2;

	/* name */
	if (append_str(&extra, &extra_len, name) < 0) { free(extra); return -1; }

	/* val_type */
	tmp = realloc(extra, extra_len + 1);
	if (!tmp) { free(extra); return -1; }
	tmp[extra_len] = val_type;
	extra = tmp;
	extra_len++;

	uint32_t msg_len = 0;
	uint8_t *msg = build_msg(MSG_FACE_VAR_SET, b->surface_id, extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return -1;

	int rc = ipc_client_send(b->face_conn, msg, msg_len);
	free(msg);
	return rc;
}

/* --- Receive --- */

int masque_bind_recv(masque_bind_t *b, uint8_t *out_type,
                     uint16_t *out_surface_id,
                     uint8_t **out_payload, uint16_t *out_payload_len) {
	if (!b || !b->conn) return -1;

	/* Try FACE connection first (after handoff), then BIND */
	ipc_client_t *src = b->face_conn ? b->face_conn : b->conn;

	ipc_event_t *evt = ipc_client_read_event(src);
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
		if (*out_payload) {
			memcpy(*out_payload, p + 3, *out_payload_len);
		} else {
			*out_payload_len = 0;
		}
	} else {
		*out_payload = NULL;
	}

	/* Parse special messages */
	if (*out_type == MSG_OK_GET_READY && *out_payload_len >= 4) {
		b->session_id = unpack_u32(*out_payload);
	} else if (*out_type == MSG_OK_SURFACE && *out_payload_len >= 2) {
		b->surface_id = unpack_u16(*out_payload);
		/* Face URI follows surface_id — extract and connect */
		uint16_t off = 2;
		if (off + 2 <= *out_payload_len) {
			uint16_t uri_len = unpack_u16(*out_payload + off);
			off += 2;
			if (off + uri_len <= *out_payload_len) {
				char *uri = malloc(uri_len + 1);
				if (uri) {
					memcpy(uri, *out_payload + off, uri_len);
					uri[uri_len] = '\0';
					b->face_conn = ipc_client_connect(uri);
					free(uri);
				}
			}
		}
	}

	ipc_event_free(evt);
	return 1;
}

/* --- Event loop --- */

int masque_bind_poll(masque_bind_t *b, int timeout_ms) {
	if (!b || !b->conn) return -1;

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

	return poll(fds, nfds, timeout_ms);
}

/* --- Error --- */

const char *masque_bind_error_string(int err) {
	return ipc_err_str(err);
}
