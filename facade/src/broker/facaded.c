/* facaded.c */
/* Reference broker daemon — BIND + FACE sockets, session management */

#include "facaded.h"
#include "internal.h"
#include "peer.h"
#include "session/session.h"
#include "lifecycle/teardown.h"
#include "spawn.h"
#include "admin/admin.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <time.h>
#include <sys/wait.h>

/* --- Forward declarations for session handlers --- */

int facaded_handle_hello(facaded_t *m, int handle,
                         const uint8_t *payload, uint16_t len);
int facaded_handle_register(facaded_t *m, int handle,
                            const uint8_t *payload, uint16_t len);
int facaded_handle_quit(facaded_t *m, int handle);
int facaded_handle_close_surface(facaded_t *m, int handle,
                                  uint16_t surface_id);
int facaded_handle_face_hello(facaded_t *m, int handle,
                               const uint8_t *payload, uint16_t len);
int facaded_handle_face_ready(facaded_t *m, int handle,
                               uint32_t session_id, uint32_t surface_id);
int facaded_handle_disconnect(facaded_t *m, int handle);
int facaded_handle_face_disconnect(facaded_t *m, int handle);
int facaded_handle_send_blueprint(facaded_t *m, int handle,
                                   const uint8_t *payload, uint16_t len);
int facaded_handle_use_blueprint(facaded_t *m, int handle,
                                  const uint8_t *payload, uint16_t len);
/* (admin dispatch goes to ops.on_admin — see below) */

/* --- Forward declaration for g_running --- */
static volatile sig_atomic_t g_running = 1;

/* --- Command handler type --- */

typedef int (*cmd_handler_t)(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len);

/* --- BIND command handlers --- */

static int handle_hello(facaded_t *m, int handle,
                        uint16_t session_id, uint8_t surface_id,
                        const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id;
	return facaded_handle_hello(m, handle, payload, payload_len);
}

static int handle_quit(facaded_t *m, int handle,
                       uint16_t session_id, uint8_t surface_id,
                       const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id; (void)payload; (void)payload_len;
	return facaded_handle_quit(m, handle);
}

static int handle_shutdown(facaded_t *m, int handle,
                           uint16_t session_id, uint8_t surface_id,
                           const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id; (void)payload; (void)payload_len;
	log_info("SHUTDOWN: requested by client %d", handle);
	g_running = 0;
	return 0;
}

static int handle_send_blueprint(facaded_t *m, int handle,
                                 uint16_t session_id, uint8_t surface_id,
                                 const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id;
	return facaded_handle_send_blueprint(m, handle, payload, payload_len);
}

static int handle_use_blueprint(facaded_t *m, int handle,
                                uint16_t session_id, uint8_t surface_id,
                                const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id;
	return facaded_handle_use_blueprint(m, handle, payload, payload_len);
}

static int handle_register(facaded_t *m, int handle,
                           uint16_t session_id, uint8_t surface_id,
                           const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id;
	return facaded_handle_register(m, handle, payload, payload_len);
}

static int handle_close(facaded_t *m, int handle,
                        uint16_t session_id, uint8_t surface_id,
                        const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)payload; (void)payload_len;
	log_info("BIND: CLOSE surface=%d client=%d", surface_id, handle);
	return facaded_handle_close_surface(m, handle, surface_id);
}

static int handle_reopen_request(facaded_t *m, int handle,
                                 uint16_t session_id, uint8_t surface_id,
                                 const uint8_t *payload, uint16_t payload_len) {
	(void)session_id;
	return facaded_handle_reopen_request(m, handle, surface_id,
	                                     payload, payload_len);
}

/* App → peer: FACE_VAR / FACE_SIGNAL on bind (remote face, face_conn NULL).
 * Also the gated-mirror path (A1): when observers exist, bind copies vars
 * here so we can fan-out to observer FACE sockets. Snapshot bursts
 * (CMD_BIND_SNAPSHOT armed snap_left) go to one dest only (A3). */
static void observer_deliver_data(facaded_t *m, facade_session_t *s,
                                  uint8_t surface_id, uint8_t to_cmd,
                                  const uint8_t *payload, uint16_t payload_len)
{
	facade_surface_t *surf = surface_find_by_session(s, surface_id);
	if (!surf || surf->observer_count == 0) return;

	msg_buf_t msg = msg_begin(to_cmd, (uint16_t)s->id, surface_id);
	if (payload_len) {
		uint8_t *tmp = realloc(msg.data, msg.len + payload_len);
		if (tmp) {
			memcpy(tmp + msg.len, payload, payload_len);
			msg.data = tmp;
			msg.len += payload_len;
		}
	}

	if (surf->snap_left > 0 && surf->snap_dest >= 0) {
		msg_send(m->face_srv, surf->snap_dest, &msg);
		surf->snap_left--;
		if (surf->snap_left == 0)
			surf->snap_dest = -1;
		return;
	}
	surface_observer_fanout(m, surf, &msg);
	free(msg.data);
}

/* App → facaded: snapshot burst header. dest_handle is echoed back from
 * CMD_BIND_OBSERVERS so the following n FACE_VAR go to that observer only. */
static int handle_bind_snapshot(facaded_t *m, int handle,
                                uint16_t session_id, uint8_t surface_id,
                                const uint8_t *payload, uint16_t payload_len)
{
	(void)session_id;
	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s || payload_len < 4) return -1;
	facade_surface_t *surf = surface_find_by_session(s, surface_id);
	if (!surf) return -1;
	uint16_t dest = unpack_u16(payload);
	uint16_t n = unpack_u16(payload + 2);
	surf->snap_dest = (int)dest;
	surf->snap_left = n;
	log_debug("BIND_SNAPSHOT s%u/%u dest=%u n=%u",
	          s->id, surface_id, dest, n);
	return 0;
}

static int handle_bind_face_var(facaded_t *m, int handle,
                                uint16_t session_id, uint8_t surface_id,
                                const uint8_t *payload, uint16_t payload_len) {
	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) {
		log_warn("BIND: FACE_VAR from unknown handle %d", handle);
		return -1;
	}
	observer_deliver_data(m, s, surface_id, CMD_VAR_SET,
	                      payload, payload_len);
	return peer_forward_app_data(m, s, CMD_FACE_VAR, surface_id,
	                             payload, payload_len);
}

static int handle_bind_face_signal(facaded_t *m, int handle,
                                   uint16_t session_id, uint8_t surface_id,
                                   const uint8_t *payload, uint16_t payload_len) {
	facade_session_t *s = session_find_by_handle(m, handle);
	if (!s) {
		log_warn("BIND: FACE_SIGNAL from unknown handle %d", handle);
		return -1;
	}
	observer_deliver_data(m, s, surface_id, CMD_SIGNAL_SEND,
	                      payload, payload_len);
	return peer_forward_app_data(m, s, CMD_FACE_SIGNAL, surface_id,
	                             payload, payload_len);
}

/* --- Admin/state command range check --- */
/* Ranges are not contiguous: SIGNAL 0x59–0x5A and BIND_* 0x6C–0x6D sit
 * between the write and STATE blocks, so the new network opcodes are
 * named here rather than widening the range over foreign commands. */

static inline int is_admin_cmd(uint8_t cmd) {
	return (cmd >= CMD_ADD_BLUEPRINT && cmd <= CMD_SET_I18N)
	    || cmd == CMD_SET_NETWORK
	    || cmd == CMD_SET_LOG;
}

static inline int is_state_cmd(uint8_t cmd) {
	return (cmd >= CMD_STATE_ACK && cmd <= CMD_STATE_VARS)
	    || cmd == CMD_STATE_NETWORK
	    || cmd == CMD_STATE_LOG;
}

/* N3: loopback host in a quic:// URI (peer auth policy for non-open listen). */
static int quic_uri_is_loopback(const char *uri) {
	if (!uri) return 0;
	const char *p = strstr(uri, "://");
	p = p ? p + 3 : uri;
	if (*p == '[') { /* [::1] or [::] */
		const char *e = strchr(p, ']');
		if (!e) return 0;
		size_t n = (size_t)(e - p - 1);
		return (n == 3 && strncmp(p + 1, "::1", 3) == 0);
	}
	char host[256];
	size_t i = 0;
	while (p[i] && p[i] != ':' && p[i] != '/' && i + 1 < sizeof(host)) {
		host[i] = p[i];
		i++;
	}
	host[i] = '\0';
	if (strcmp(host, "localhost") == 0) return 1;
	if (strcmp(host, "127.0.0.1") == 0) return 1;
	if (strncmp(host, "127.", 4) == 0) return 1; /* 127.0.0.0/8 */
	return 0;
}

/* --- BIND command jump table --- */

static cmd_handler_t bind_handlers[CMD_COUNT] = {
	[CMD_HELLO]         = handle_hello,
	[CMD_QUIT]          = handle_quit,
	[CMD_SHUTDOWN]      = handle_shutdown,
	[CMD_SEND_BLUEPRINT] = handle_send_blueprint,
	[CMD_USE_BLUEPRINT]  = handle_use_blueprint,
	[CMD_REGISTER]      = handle_register,
	[CMD_CLOSE]         = handle_close,
	[CMD_REOPEN_REQUEST] = handle_reopen_request,
	/* Remote face: app sends these on bind when face_conn is NULL.
	 * Gated-mirror: same cmds when observers are present (A1). */
	[CMD_FACE_VAR]      = handle_bind_face_var,
	[CMD_FACE_SIGNAL]   = handle_bind_face_signal,
	[CMD_BIND_SNAPSHOT] = handle_bind_snapshot,
};

/* --- FACE command handlers --- */

static int handle_face_hello(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id;
	return facaded_handle_face_hello(m, handle, payload, payload_len);
}

static int handle_face_ready(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	(void)payload; (void)payload_len;
	log_info("FACE_READY from handle=%d wire=s%u/%u", handle, session_id, surface_id);
	return facaded_handle_face_ready(m, handle, session_id, surface_id);
}

static int handle_face_close(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len) {
	uint8_t reason = REASON_USER_CLOSED;
	if (payload_len >= 1)
		reason = payload[0];
	log_info("FACE: CLOSE from handle=%d s%u/%u reason=%s",
	         handle, session_id, surface_id, reason_name(reason));
	return facaded_handle_face_close(m, handle, session_id, surface_id, reason);
}

static int handle_face_reopen_result(facaded_t *m, int handle,
                                     uint16_t session_id, uint8_t surface_id,
                                     const uint8_t *payload, uint16_t payload_len) {
	(void)handle;
	return facaded_handle_reopen_result(m, handle, session_id, surface_id,
	                                    payload, payload_len);
}

static int handle_face_sessions(facaded_t *m, int handle,
                                uint16_t session_id, uint8_t surface_id,
                                const uint8_t *payload, uint16_t payload_len) {
	(void)session_id; (void)surface_id; (void)payload; (void)payload_len;
	return facaded_handle_face_sessions(m, handle);
}

static int handle_face_attach(facaded_t *m, int handle,
                              uint16_t session_id, uint8_t surface_id,
                              const uint8_t *payload, uint16_t payload_len) {
	return facaded_handle_face_attach(m, handle, session_id, surface_id,
	                                  payload, payload_len);
}

static int handle_face_release(facaded_t *m, int handle,
                               uint16_t session_id, uint8_t surface_id,
                               const uint8_t *payload, uint16_t payload_len) {
	return facaded_handle_face_release(m, handle, session_id, surface_id,
	                                   payload, payload_len);
}

/* --- FACE command jump table --- */

static cmd_handler_t face_handlers[CMD_COUNT] = {
	[CMD_FACE_HELLO]    = handle_face_hello,
	[CMD_FACE_READY]    = handle_face_ready,
	[CMD_CLOSE]         = handle_face_close,
	[CMD_REOPEN_RESULT] = handle_face_reopen_result,
	[CMD_FACE_SESSIONS] = handle_face_sessions,
	[CMD_FACE_ATTACH]   = handle_face_attach,
	[CMD_FACE_RELEASE]  = handle_face_release,
	[CMD_WHEEL_TAKE]    = facaded_handle_wheel_take,
	[CMD_WHEEL_RELEASE] = facaded_handle_wheel_release,
	[CMD_FACE_VAR]      = facaded_handle_face_var,
	[CMD_FACE_SIGNAL]   = facaded_handle_face_signal,
};

/* --- Signal handling --- */

static void handle_signal(int sig) {
	(void)sig;
	g_running = 0;
}

/* --- Core API --- */

facaded_t *facaded_create(const char *bind_uri, const char *face_uri) {
	facaded_t *m = calloc(1, sizeof(*m));
	if (!m) return NULL;

	for (int i = 0; i < 8; i++) {
		m->peer_inbound[i] = -1;
		m->peer_proxy_fds[i] = -1;
		m->peer_proxy_sess[i] = 0;
	}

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
	/* Surface ids are per-session (Topology A). */

	/* QUIC server — created later in facaded_start if configured */

	log_info("facaded created: bind=%s face=%s", bind_uri, face_uri);
	return m;
}

int facaded_start(facaded_t *m) {
	if (!m) return -1;

	signal(SIGINT, handle_signal);
	signal(SIGTERM, handle_signal);
	/* Auto-reap face children. Without this, SIGKILL'd faces stay zombies
	 * and kill(pid, 0) still succeeds — the idle-kill check looks like a
	 * no-op to callers. */
	signal(SIGCHLD, SIG_IGN);

	/* Start QUIC listener if configured */
	if (m->config && m->config->quic_listen && m->config->quic_listen[0]) {
		const char *quic_uri = m->config->quic_listen;

		/* N3: non-loopback listen without PSK is an open peer — refuse.
		 * Loopback without PSK still starts (peer HELLO is denied in peer.c). */
		if ((!m->config->quic_psk || !m->config->quic_psk[0]) &&
		    !quic_uri_is_loopback(quic_uri)) {
			log_error("QUIC: refuse non-loopback listen %s without quic_psk (deny-by-default)",
			          quic_uri);
			return -1;
		}

		/* Set cert/key env vars for quic_transport */
		if (m->config->quic_cert && m->config->quic_cert[0])
			setenv("FACADE_QUIC_CERT", m->config->quic_cert, 1);
		if (m->config->quic_key && m->config->quic_key[0])
			setenv("FACADE_QUIC_KEY", m->config->quic_key, 1);

		const facade_server_ops_t *ops = transport_server_ops(quic_uri);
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

	/* N2: dial configured peers (no-op if [peers] empty / no HAVE_QUIC) */
	peer_connect_all(m);

	log_info("facaded started");
	return 0;
}

void facaded_stop(facaded_t *m) {
	if (!m) return;
	g_running = 0;
	log_info("facaded stopping");
}

void facaded_free(facaded_t *m) {
	if (!m) return;

	peer_shutdown(m);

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
	/* store/config are host-owned (policy) — the host frees them. */

	free(m);
	log_info("facaded freed");
}

int facaded_poll(facaded_t *m, int timeout_ms) {
	if (!m) return -1;
	/* Honor TERM/INT/SHUTDOWN/facaded_stop. Tricky: g_running used to be
	 * write-only — the signal handler set it and nothing read it, so
	 * facaded ignored SIGTERM. update.sh then hit ETXTBSY on `cp` of the
	 * still-mapped binary and its setsid fallback spawned a second broker.
	 * Returning -1 ends main's poll loop cleanly (exit 0, so systemd
	 * Restart=on-failure does not respawn). */
	if (!g_running) return -1;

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
	if (n < 0) return n;

	/* Timers must fire even when poll times out. Tricky: returning early
	 * on n==0 left kill_deadline/close_deadline unwatched while the face
	 * sat idle (no IPC), so the face was never reaped. */
	time_t now = time(NULL);
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		for (uint32_t j = 0; j < s->surface_count; j++) {
			facade_surface_t *surf = &s->surfaces[j];
			uint8_t st = sm_state(&surf->sm);
			if ((st == SURFACE_CLOSING || st == SURFACE_REOPEN_PROMPT) &&
			    surf->close_deadline > 0 && now >= surf->close_deadline) {
				log_warn("CLOSE_TIMEOUT: surface %u state=%u too long",
				         surf->id, st);
				lifecycle_surface_teardown(m, s, surf, TEARDOWN_TIMEOUT);
			}
		}
	}

	/* Pending FACE_ATTACH(TAKE) hello deadline → spawn fallback. */
	facaded_attach_timeouts(m, now);

	/* Stylesheet mtime watch → CMD_CONFIG (Phase 7 hot-reload). */
	surface_style_watch(m, now);

	/* Check for pending face kills (non-blocking) */
	for (uint32_t i = 0; i < m->face_count; i++) {
		facade_face_t *f = &m->faces[i];
		if (f->kill_deadline > 0 && now >= f->kill_deadline) {
			log_info("KILL_TIMEOUT: FACE pid=%d force killing", f->face_pid);
			if (f->face_pid > 0) {
				kill(f->face_pid, SIGKILL);
				waitpid(f->face_pid, NULL, WNOHANG);
			}
			/* Face is gone: unlink here. FACE_DISCONNECT will see a
			 * zeroed entry ("unknown handle") and cannot clean up. */
			facade_sock_unlink(f->face_uri);
			free(f->face_type);
			free(f->face_uri);
			memset(f, 0, sizeof(*f));
		}
	}

	/* N2: drain outbound peers + face proxies every tick — including poll
	 * timeouts. Tricky: early-return on n==0 used to skip this, so a quiet
	 * bind/face never drained peer CONNECT and HELLO never went out. */
	peer_poll_out(m);
	peer_proxy_poll(m);

	if (n == 0) return 0;

	/* Process BIND events (index 0) */
	if (nfds > 0 && (fds[0].revents & POLLIN)) {
		ipc_event_t *evt = ipc_server_read_event(m->bind_srv);
		if (evt) {
			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				log_debug("BIND: client %d connected", evt->client_handle);
				break;
			case IPC_EVENT_DISCONNECT:
				log_warn("FACADED: BIND client %d disconnected from IPC server", evt->client_handle);
				facaded_handle_disconnect(m, evt->client_handle);
				break;
			case IPC_EVENT_MSG: {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen < WIRE_HEADER_SIZE) break;
				uint8_t cmd = p[0];
				uint16_t session_id = unpack_u16(p + 1);
				uint8_t surface_id = p[3];
				const uint8_t *payload = p + WIRE_HEADER_SIZE;
				uint16_t payload_len = plen - WIRE_HEADER_SIZE;

				if (cmd == CMD_EXPANDED) {
					log_warn("BIND: expanded frame (sasquatch), not mine");
					break;
				}
				if (cmd == CMD_RELAY) {
					log_warn("BIND: relay frame (dexterity), not mine");
					break;
				}
				if (cmd >= 0xE0) {
					log_error("BIND: private/unassigned cmd 0x%02X "
					          "(zone 0xE0-0xFE is unowned)", cmd);
					break;
				}

				if (is_admin_cmd(cmd) || is_state_cmd(cmd)) {
					if (m->ops.on_admin)
						m->ops.on_admin(m->ops.ud, evt->client_handle,
						                cmd, payload, payload_len);
					else
						log_warn("ADMIN: cmd %d from client %d rejected "
						         "(no on_admin hook)", cmd, evt->client_handle);
					break;
				}

				if (cmd >= CMD_COUNT || !bind_handlers[cmd]) {
					log_warn("BIND: unknown cmd %d", cmd);
					break;
				}

				bind_handlers[cmd](m, evt->client_handle,
				                   session_id, surface_id,
				                   payload, payload_len);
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
				facaded_handle_face_disconnect(m, evt->client_handle);
				break;
			case IPC_EVENT_MSG: {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen < WIRE_HEADER_SIZE) break;
				uint8_t cmd = p[0];
				uint16_t session_id = unpack_u16(p + 1);
				uint8_t surface_id = p[3];
				const uint8_t *payload = p + WIRE_HEADER_SIZE;
				uint16_t payload_len = plen - WIRE_HEADER_SIZE;

				if (cmd == CMD_EXPANDED) {
					log_warn("FACE: expanded frame (sasquatch), not mine");
					break;
				}
				if (cmd == CMD_RELAY) {
					log_warn("FACE: relay frame (dexterity), not mine");
					break;
				}
				if (cmd >= 0xE0) {
					log_error("FACE: private/unassigned cmd 0x%02X "
					          "(zone 0xE0-0xFE is unowned)", cmd);
					break;
				}

				if (cmd >= CMD_COUNT || !face_handlers[cmd]) {
					log_warn("FACE: unknown cmd %d", cmd);
					break;
				}

				face_handlers[cmd](m, evt->client_handle,
				                   session_id, surface_id,
				                   payload, payload_len);
			}
			}
			ipc_event_free(evt);
		}
	}

	/* Process QUIC events (index 2) — same wire protocol as FACE */
	if (nfds > 2 && (fds[2].revents & POLLIN)) {
		const facade_server_ops_t *qops = m->quic_srv->server_ops;
		ipc_event_t *evt = qops->server_read_event(m->quic_srv);
		if (evt) {
			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				log_debug("QUIC: client %d connected", evt->client_handle);
				break;
			case IPC_EVENT_DISCONNECT:
				log_debug("QUIC: client %d disconnected", evt->client_handle);
				/* Peer handle ≠ face handle — clear inbound slot only.
				 * Unauthenticated QUIC was never a face (N3). */
				if (peer_is_inbound(m, evt->client_handle)) {
					for (int i = 0; i < 8; i++)
						if (m->peer_inbound[i] == evt->client_handle)
							m->peer_inbound[i] = -1;
					log_warn("PEER: inbound handle %d dropped", evt->client_handle);
				} else {
					log_debug("QUIC: unauthenticated handle %d dropped", evt->client_handle);
				}
				break;
			case IPC_EVENT_MSG: {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint16_t plen = (uint16_t)evt->len;
				if (plen < WIRE_HEADER_SIZE) break;
				uint8_t cmd = p[0];

				if (cmd == CMD_EXPANDED) {
					log_warn("QUIC: expanded frame (sasquatch), not mine");
					break;
				}
				if (cmd == CMD_RELAY) {
					log_warn("QUIC: relay frame (dexterity), not mine");
					break;
				}
				if (cmd >= 0xE0) {
					log_error("QUIC: private/unassigned cmd 0x%02X "
					          "(zone 0xE0-0xFE is unowned)", cmd);
					break;
				}

				/* N3: QUIC is broker↔broker only. Clients (app/face/ctl)
				 * stay on UDS — no face_handlers fallthrough. Wrong PSK
				 * leaves the handle out of peer_inbound, so later frames
				 * are dropped here (also: local TAKE never inherited). */
				if (cmd == CMD_HELLO) {
					peer_handle_hello(m, evt->client_handle,
					    p + WIRE_HEADER_SIZE, plen - WIRE_HEADER_SIZE);
					break;
				}
				if (peer_is_inbound(m, evt->client_handle)) {
					peer_handle_frame(m, evt->client_handle, p, plen);
					break;
				}
				log_warn("QUIC: drop cmd=0x%02x from unauthenticated handle %d",
				         cmd, evt->client_handle);
			}
			}
			ipc_event_free(evt);
		}
	}

	return 0;
}

int facaded_bind_fd(const facaded_t *m) {
	return m && m->bind_srv ? ipc_server_get_event_fd(m->bind_srv) : -1;
}

int facaded_face_fd(const facaded_t *m) {
	return m && m->face_srv ? ipc_server_get_event_fd(m->face_srv) : -1;
}
