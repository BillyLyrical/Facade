/* masqued.c */
/* Reference broker daemon — BIND + FACE sockets, session management */

#include "masqued.h"
#include "internal.h"
#include "session/session.h"
#include "admin/admin.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <time.h>

/* --- Pack/unpack --- */

void pack_u16(uint8_t *buf, uint16_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

void pack_u32(uint8_t *buf, uint32_t val) {
	buf[0] = (uint8_t)(val & 0xFF);
	buf[1] = (uint8_t)((val >> 8) & 0xFF);
	buf[2] = (uint8_t)((val >> 16) & 0xFF);
	buf[3] = (uint8_t)((val >> 24) & 0xFF);
}

uint16_t unpack_u16(const uint8_t *buf) {
	return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

uint32_t unpack_u32(const uint8_t *buf) {
	return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
	       ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

void pack_i16(uint8_t *buf, int16_t val) {
	pack_u16(buf, (uint16_t)val);
}

void pack_i32(uint8_t *buf, int32_t val) {
	pack_u32(buf, (uint32_t)val);
}

int16_t unpack_i16(const uint8_t *buf) {
	return (int16_t)unpack_u16(buf);
}

int32_t unpack_i32(const uint8_t *buf) {
	return (int32_t)unpack_u32(buf);
}

/* --- Message builder --- */

msg_buf_t msg_begin(uint8_t type, uint8_t sub, int32_t session,
                    int16_t surface, uint8_t flags,
                    int32_t seq, int16_t corr_id) {
	msg_buf_t m = {0};
	m.len = WIRE_HEADER_SIZE;
	m.data = malloc(m.len);
	if (m.data) {
		m.data[0] = type;
		pack_i32(m.data + 1, session);
		pack_i16(m.data + 5, surface);
		m.data[7] = sub;
		m.data[8] = flags;
		pack_i32(m.data + 9, seq);
		pack_i16(m.data + 13, corr_id);
	}
	return m;
}

int msg_append_u8(msg_buf_t *m, uint8_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 1);
	if (!tmp) return -1;
	tmp[m->len] = val;
	m->data = tmp;
	m->len++;
	return 0;
}

int msg_append_u16(msg_buf_t *m, uint16_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 2);
	if (!tmp) return -1;
	pack_u16(tmp + m->len, val);
	m->data = tmp;
	m->len += 2;
	return 0;
}

int msg_append_u32(msg_buf_t *m, uint32_t val) {
	uint8_t *tmp = realloc(m->data, m->len + 4);
	if (!tmp) return -1;
	pack_u32(tmp + m->len, val);
	m->data = tmp;
	m->len += 4;
	return 0;
}

int msg_append_str(msg_buf_t *m, const char *s) {
	uint16_t len = s ? (uint16_t)strlen(s) : 0;
	if (msg_append_u16(m, len) < 0) return -1;
	if (len > 0) {
		uint8_t *tmp = realloc(m->data, m->len + len);
		if (!tmp) return -1;
		memcpy(tmp + m->len, s, len);
		m->data = tmp;
		m->len += len;
	}
	return 0;
}

int msg_send(ipc_server_t *srv, int handle, msg_buf_t *m) {
	int rc = ipc_server_send(srv, handle, m->data, m->len);
	free(m->data);
	m->data = NULL;
	m->len = 0;
	return rc;
}

/* --- String reader --- */

const char *read_str(const uint8_t *payload, uint16_t len, uint16_t *offset) {
	if (*offset + 2 > len) return NULL;
	uint16_t slen = unpack_u16(payload + *offset);
	*offset += 2;
	if (*offset + slen > len) return NULL;
	char *s = malloc(slen + 1);
	if (!s) return NULL;
	memcpy(s, payload + *offset, slen);
	s[slen] = '\0';
	*offset += slen;
	return s;
}

/* --- Forward declarations for session handlers --- */

int masqued_handle_hello(masqued_t *m, int handle,
                         const uint8_t *payload, uint16_t len);
int masqued_handle_register(masqued_t *m, int handle,
                            const uint8_t *payload, uint16_t len);
int masqued_handle_quit(masqued_t *m, int handle);
int masqued_handle_close_surface(masqued_t *m, int handle,
                                  uint16_t surface_id);
int masqued_handle_face_hello(masqued_t *m, int handle,
                               const uint8_t *payload, uint16_t len);
int masqued_handle_face_ready(masqued_t *m, int handle,
                               uint32_t surface_id);
int masqued_handle_disconnect(masqued_t *m, int handle);
int masqued_handle_face_disconnect(masqued_t *m, int handle);

/* --- Signal handling --- */

static volatile sig_atomic_t g_running = 1;

static void handle_signal(int sig) {
	(void)sig;
	g_running = 0;
}

/* --- Core API --- */

masqued_t *masqued_create(const char *bind_uri, const char *face_uri) {
	masqued_t *m = calloc(1, sizeof(*m));
	if (!m) return NULL;

	m->bind_srv = ipc_server_init(bind_uri, 0);
	if (!m->bind_srv) {
		log_error("failed to bind BIND socket: %s", bind_uri);
		free(m);
		return NULL;
	}

	m->face_srv = ipc_server_init(face_uri, 0);
	if (!m->face_srv) {
		log_error("failed to bind FACE socket: %s", face_uri);
		ipc_server_destroy(m->bind_srv);
		free(m);
		return NULL;
	}

	/* Store FACE URI for spawn */
	char face_url[512];
	snprintf(face_url, sizeof(face_url), "unix://%s", face_uri);
	m->face_uri = strdup(face_url);

	m->next_session_id = 1;
	m->next_surface_id = 1;

	/* QUIC server — created later in masqued_start if configured */

	log_info("masqued created: bind=%s face=%s", bind_uri, face_uri);
	return m;
}

int masqued_start(masqued_t *m) {
	if (!m) return -1;

	signal(SIGINT, handle_signal);
	signal(SIGTERM, handle_signal);

	/* Start QUIC listener if configured */
	if (m->config && m->config->quic_listen && m->config->quic_listen[0]) {
		const char *quic_uri = m->config->quic_listen;

		/* Set cert/key env vars for quic_transport */
		if (m->config->quic_cert && m->config->quic_cert[0])
			setenv("MASQUE_QUIC_CERT", m->config->quic_cert, 1);
		if (m->config->quic_key && m->config->quic_key[0])
			setenv("MASQUE_QUIC_KEY", m->config->quic_key, 1);

		const masque_server_ops_t *ops = transport_server_ops(quic_uri);
		if (!ops) {
			log_error("QUIC: no transport for URI %s", quic_uri);
			return -1;
		}

		m->quic_srv = calloc(1, sizeof(*m->quic_srv));
		if (!m->quic_srv) return -1;
		m->quic_srv->server_ops = ops;

		if (ops->server_init(m->quic_srv, quic_uri, 0) != 0) {
			log_error("QUIC: failed to init server on %s", quic_uri);
			free(m->quic_srv);
			m->quic_srv = NULL;
			return -1;
		}
		log_info("QUIC listener started on %s", quic_uri);
	}

	log_info("masqued started");
	return 0;
}

void masqued_stop(masqued_t *m) {
	if (!m) return;
	g_running = 0;
	log_info("masqued stopping");
}

void masqued_free(masqued_t *m) {
	if (!m) return;

	/* Kill all face processes before cleanup */
	for (uint32_t i = 0; i < m->face_count; i++) {
		if (m->faces[i].face_pid > 0) {
			log_info("SHUTDOWN: killing face pid=%d type='%s'",
			         m->faces[i].face_pid,
			         m->faces[i].face_type ? m->faces[i].face_type : "?");
			kill(m->faces[i].face_pid, SIGTERM);
		}
		free(m->faces[i].face_type);
		free(m->faces[i].face_uri);
	}
	free(m->faces);

	for (uint32_t i = 0; i < m->session_count; i++)
		session_free(&m->sessions[i]);
	free(m->sessions);

	if (m->bind_srv) ipc_server_destroy(m->bind_srv);
	if (m->face_srv) ipc_server_destroy(m->face_srv);
	if (m->quic_srv && m->quic_srv->server_ops)
		m->quic_srv->server_ops->server_destroy(m->quic_srv);
	free(m->quic_srv);
	if (m->face_uri) free(m->face_uri);
	if (m->store) store_close(m->store);
	if (m->config) config_free(m->config);

	free(m);
	log_info("masqued freed");
}

int masqued_poll(masqued_t *m, int timeout_ms) {
	if (!m) return -1;

	/* Poll BIND, FACE, and optionally QUIC event fds */
	struct pollfd fds[3];
	int nfds = 0;

	if (m->bind_srv) {
		fds[nfds].fd = ipc_server_get_event_fd(m->bind_srv);
		fds[nfds].events = POLLIN;
		nfds++;
	}
	if (m->face_srv) {
		fds[nfds].fd = ipc_server_get_event_fd(m->face_srv);
		fds[nfds].events = POLLIN;
		nfds++;
	}
	if (m->quic_srv && m->quic_srv->server_ops) {
		int qfd = m->quic_srv->server_ops->server_get_event_fd(m->quic_srv);
		if (qfd >= 0) {
			fds[nfds].fd = qfd;
			fds[nfds].events = POLLIN;
			nfds++;
		}
	}

	if (nfds == 0) return -1;

	int n = poll(fds, nfds, timeout_ms);
	if (n <= 0) return n;

	/* Check for SURFACE_CLOSING timeouts */
	time_t now = time(NULL);
	for (uint32_t i = 0; i < m->session_count; i++) {
		masque_session_t *s = &m->sessions[i];
		for (uint32_t j = 0; j < s->surface_count; j++) {
			masque_surface_t *surf = &s->surfaces[j];
			if (surf->state == SURFACE_CLOSING &&
			    surf->close_deadline > 0 && now >= surf->close_deadline) {
				log_warn("CLOSE_TIMEOUT: surface %u CLOSING too long, sending CLOSE_ACK", surf->id);
				if (surf->face_idx != UINT32_MAX && surf->face_idx < m->face_count) {
					masque_face_t *f = &m->faces[surf->face_idx];
					msg_buf_t ack = msg_begin(CMD_SURFACE, SUB_CLOSE_ACK, 0, (int16_t)surf->id, 0, 0, 0);
					msg_send(m->face_srv, f->face_handle, &ack);
					if (f->ref_count > 0) f->ref_count--;
					if (f->ref_count == 0 && f->face_pid > 0) {
						kill(f->face_pid, SIGTERM);
						free(f->face_type);
						free(f->face_uri);
						memset(f, 0, sizeof(*f));
					}
				}
				surf->state = SURFACE_DEAD;
			}
		}
	}

	/* Process BIND events (index 0) */
	if (nfds > 0 && (fds[0].revents & POLLIN)) {
		ipc_event_t *evt = ipc_server_read_event(m->bind_srv);
		if (evt) {
			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				log_debug("BIND: client %d connected", evt->client_handle);
				break;
			case IPC_EVENT_DISCONNECT:
				log_warn("MASQUED: BIND client %d disconnected from IPC server", evt->client_handle);
				masqued_handle_disconnect(m, evt->client_handle);
				break;
			case IPC_EVENT_MSG: {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen < WIRE_HEADER_SIZE) break;
				uint8_t type = p[0];
				int32_t session_id = unpack_i32(p + 1);
				int16_t surface_id = unpack_i16(p + 5);
				uint8_t sub = p[7];
				uint8_t flags = p[8];
				int32_t seq = unpack_i32(p + 9);
				int16_t corr_id = unpack_i16(p + 13);
				(void)session_id; (void)flags; (void)seq; (void)corr_id;
				const uint8_t *payload = p + WIRE_HEADER_SIZE;
				uint16_t payload_len = plen - WIRE_HEADER_SIZE;

				switch (type) {
				case CMD_SYSTEM:
				switch (sub) {
				case SUB_HELLO:
					masqued_handle_hello(m, evt->client_handle,
					                      payload, payload_len);
					break;
				case SUB_QUIT:
					masqued_handle_quit(m, evt->client_handle);
					break;
				case SUB_SHUTDOWN:
					log_info("SHUTDOWN: requested by client %d", evt->client_handle);
					g_running = 0;
					break;
				default:
					log_warn("BIND: unknown CMD_SYSTEM sub %d", sub);
					break;
				}
				break;

				case CMD_BLUEPRINT:
				switch (sub) {
				case SUB_SEND_BLUEPRINT:
					masqued_handle_send_blueprint(m, evt->client_handle,
					                              payload, payload_len);
					break;
				case SUB_USE_BLUEPRINT:
					masqued_handle_use_blueprint(m, evt->client_handle,
					                             payload, payload_len);
					break;
				default:
					log_warn("BIND: unknown CMD_BLUEPRINT sub %d", sub);
					break;
				}
				break;

				case CMD_SURFACE:
				switch (sub) {
				case SUB_REGISTER:
					masqued_handle_register(m, evt->client_handle,
					                         payload, payload_len);
					break;
				case SUB_CLOSE: {
					log_info("BIND: received CMD_SURFACE+SUB_CLOSE surface=%d client=%d", surface_id, evt->client_handle);
					uint16_t close_sid = (uint16_t)(surface_id > 0 ? surface_id : -surface_id);
					masqued_handle_close_surface(m, evt->client_handle,
					                             close_sid);
					break;
				}
				default:
					log_warn("BIND: unknown CMD_SURFACE sub %d", sub);
					break;
				}
				break;

				case CMD_ADMIN:
				case CMD_STATE:
					admin_handle(m, evt->client_handle,
					             type, sub, payload, payload_len);
					break;

				case CMD_CROSSAPP:
					masqued_handle_crossapp(m, evt->client_handle, sub,
					                        session_id, surface_id,
					                        payload, payload_len);
					break;

				default:
					log_warn("BIND: unknown msg type %d sub %d", type, sub);
					break;
				}
			}
			}
			ipc_event_free(evt);
		}
	}

	/* Process FACE events (index 1) */
	if (nfds > 1 && (fds[1].revents & POLLIN)) {
		ipc_event_t *evt = ipc_server_read_event(m->face_srv);
		if (evt) {
			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				log_debug("FACE: client %d connected", evt->client_handle);
				break;
			case IPC_EVENT_DISCONNECT:
				log_debug("FACE: client %d disconnected", evt->client_handle);
				masqued_handle_face_disconnect(m, evt->client_handle);
				break;
			case IPC_EVENT_MSG: {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen < WIRE_HEADER_SIZE) break;
				uint8_t type = p[0];
				int32_t session_id = unpack_i32(p + 1);
				int16_t surface_id = unpack_i16(p + 5);
				uint8_t sub = p[7];
				(void)session_id;
				const uint8_t *payload = p + WIRE_HEADER_SIZE;
				uint16_t payload_len = plen - WIRE_HEADER_SIZE;

				switch (type) {
				case CMD_FACE:
				switch (sub) {
				case SUB_FACE_HELLO:
					masqued_handle_face_hello(m, evt->client_handle,
					                          payload, payload_len);
					break;
				case SUB_FACE_READY: {
					uint16_t msg_sid = (uint16_t)(surface_id > 0 ? surface_id : -surface_id);
					masqued_handle_face_ready(m, evt->client_handle,
					                          msg_sid);
					break;
				}
				default:
					log_warn("FACE: unknown CMD_FACE sub %d", sub);
					break;
				}
				break;

				case CMD_SURFACE:
				switch (sub) {
				case SUB_CLOSE: {
					uint16_t msg_sid = (uint16_t)(surface_id > 0 ? surface_id : -surface_id);
					log_info("FACE: CLOSE from handle=%d surface=%u", evt->client_handle, msg_sid);
					masqued_handle_face_close(m, evt->client_handle, msg_sid);
					break;
				}
				default:
					log_warn("FACE: unknown CMD_SURFACE sub %d", sub);
					break;
				}
				break;

				default:
					log_warn("FACE: unknown msg type %d sub %d", type, sub);
					break;
				}
			}
			}
			ipc_event_free(evt);
		}
	}

	/* Process QUIC events (index 2) — same wire protocol as FACE */
	if (nfds > 2 && (fds[2].revents & POLLIN)) {
		const masque_server_ops_t *qops = m->quic_srv->server_ops;
		ipc_event_t *evt = qops->server_read_event(m->quic_srv);
		if (evt) {
			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				log_debug("QUIC: client %d connected", evt->client_handle);
				break;
			case IPC_EVENT_DISCONNECT:
				log_debug("QUIC: client %d disconnected", evt->client_handle);
				masqued_handle_face_disconnect(m, evt->client_handle);
				break;
			case IPC_EVENT_MSG: {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen < WIRE_HEADER_SIZE) break;
				uint8_t type = p[0];
				int32_t session_id = unpack_i32(p + 1);
				int16_t surface_id = unpack_i16(p + 5);
				uint8_t sub = p[7];
				(void)session_id;
				const uint8_t *payload = p + WIRE_HEADER_SIZE;
				uint16_t payload_len = plen - WIRE_HEADER_SIZE;

				switch (type) {
				case CMD_FACE:
				switch (sub) {
				case SUB_FACE_HELLO:
					masqued_handle_face_hello(m, evt->client_handle,
					                          payload, payload_len);
					break;
				case SUB_FACE_READY: {
					uint16_t msg_sid = (uint16_t)(surface_id > 0 ? surface_id : -surface_id);
					masqued_handle_face_ready(m, evt->client_handle,
					                          msg_sid);
					break;
				}
				default:
					log_warn("QUIC: unknown CMD_FACE sub %d", sub);
					break;
				}
				break;

				default:
					log_warn("QUIC: unknown msg type %d sub %d", type, sub);
					break;
				}
			}
			}
			ipc_event_free(evt);
		}
	}

	return 0;
}

int masqued_bind_fd(const masqued_t *m) {
	return m && m->bind_srv ? ipc_server_get_event_fd(m->bind_srv) : -1;
}

int masqued_face_fd(const masqued_t *m) {
	return m && m->face_srv ? ipc_server_get_event_fd(m->face_srv) : -1;
}
