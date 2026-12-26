#include "ipc_server.h"
#include "socket.h"
#include "../log.h"

#include <poll.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <nng/nng.h>

#define MAX_CLIENTS 64
#define IPC_URL_MAX 160

struct ipc_server {
	nng_socket   sock;
	nng_listener listener;
	char         url[IPC_URL_MAX];
	/* Filesystem path of a unix:// listen (for unlink-on-destroy).
	 * Tidy-up: binder owns the file — created at init, removed at destroy. */
	char         fs_path[IPC_URL_MAX];
	event_pipe_t event_pipe;
	pthread_t    recv_thread;
	int          running;
	nng_mtx     *map_lock;
	nng_pipe     pipes[MAX_CLIENTS];
	int          handles[MAX_CLIENTS];
	int          next_handle;
};

static void event_write(ipc_server_t *srv, ipc_event_type_t type, int handle,
    const void *data, size_t len)
{
	ipc_event_t *evt = malloc(sizeof(*evt) + len);
	if (!evt)
		return;
	evt->type          = type;
	evt->client_handle = handle;
	evt->len           = len;
	if (data && len > 0)
		memcpy(evt->data, data, len);
	event_pipe_write(&srv->event_pipe, &evt, sizeof(evt));
}

static int handle_map_find(const ipc_server_t *srv, nng_pipe pipe)
{
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (srv->handles[i] != 0 && srv->pipes[i].id == pipe.id)
			return srv->handles[i];
	}
	return 0;
}

static nng_pipe handle_map_find_pipe(const ipc_server_t *srv, int handle)
{
	nng_pipe none = NNG_PIPE_INITIALIZER;
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (srv->handles[i] == handle)
			return srv->pipes[i];
	}
	return none;
}

static int handle_map_add(ipc_server_t *srv, nng_pipe pipe)
{
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (srv->handles[i] == 0) {
			srv->pipes[i]    = pipe;
			srv->handles[i]  = ++srv->next_handle;
			return srv->handles[i];
		}
	}
	return 0;
}

static void handle_map_remove(ipc_server_t *srv, nng_pipe pipe)
{
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (srv->handles[i] != 0 && srv->pipes[i].id == pipe.id) {
			srv->handles[i] = 0;
			return;
		}
	}
}

static void pipe_notify_cb(nng_pipe pipe, nng_pipe_ev ev, void *arg)
{
	ipc_server_t *srv = arg;

	nng_mtx_lock(srv->map_lock);

	if (ev == NNG_PIPE_EV_ADD_POST) {
		int h = handle_map_add(srv, pipe);
		if (h > 0) {
			log_ipc("server connect: handle=%d pipe=%d", h, pipe.id);
			event_write(srv, IPC_EVENT_CONNECT, h, NULL, 0);
		}
	} else if (ev == NNG_PIPE_EV_REM_POST) {
		int h = handle_map_find(srv, pipe);
		handle_map_remove(srv, pipe);
		/* Normal peer disconnect (quit, timeout, teardown) — not a fault. */
		log_debug("server pipe_remove: handle=%d pipe=%d (mapped=%d)", h, pipe.id, h);
		if (h > 0) {
			event_write(srv, IPC_EVENT_DISCONNECT, h, NULL, 0);
		}
	}

	nng_mtx_unlock(srv->map_lock);
}

static void *recv_thread(void *arg)
{
	ipc_server_t *srv = arg;

	while (srv->running) {
		nng_msg *msg = NULL;
		int      rv  = nng_recvmsg(srv->sock, &msg, 0);
		if (rv != 0)
			break;

		nng_pipe pipe = nng_msg_get_pipe(msg);
		size_t   len  = nng_msg_len(msg);
		void    *body = nng_msg_body(msg);

		nng_mtx_lock(srv->map_lock);
		int h = handle_map_find(srv, pipe);
		nng_mtx_unlock(srv->map_lock);

		if (h > 0)
			event_write(srv, IPC_EVENT_MSG, h, body, len);
		log_ipc("server recv: handle=%d len=%zu", h, len);

		nng_msg_free(msg);
	}

	return NULL;
}

ipc_server_t *ipc_server_init(const char *path, int flags)
{
	(void) flags;
	socket_ignore_sigpipe();

	static int nng_inited = 0;
	if (!nng_inited) {
		nng_init(NULL);
		nng_inited = 1;
	}

	const char *p = path;
	if (strncmp(p, "unix://", 7) == 0) p += 7;
	unlink(p);

	ipc_server_t *srv = calloc(1, sizeof(*srv));
	if (!srv)
		return NULL;

	/* Remember the fs path so destroy can unlink (socket tidy-up). */
	snprintf(srv->fs_path, sizeof(srv->fs_path), "%s", p);
	snprintf(srv->url, sizeof(srv->url), "ipc://%s", p);

	if (event_pipe_init(&srv->event_pipe) != 0) {
		free(srv);
		return NULL;
	}

	if (nng_mtx_alloc(&srv->map_lock) != 0) {
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	int rv = nng_pair1_open_poly(&srv->sock);
	if (rv != 0) {
		log_error("nng_pair1_open_poly failed: %s", nng_strerror(rv));
		nng_mtx_free(srv->map_lock);
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	rv = nng_pipe_notify(srv->sock, NNG_PIPE_EV_ADD_POST, pipe_notify_cb, srv);
	if (rv != 0) {
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	rv = nng_pipe_notify(srv->sock, NNG_PIPE_EV_REM_POST, pipe_notify_cb, srv);
	if (rv != 0) {
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	rv = nng_listener_create(&srv->listener, srv->sock, srv->url);
	if (rv != 0) {
		log_error("nng_listener_create failed: %s", nng_strerror(rv));
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	rv = nng_listener_start(srv->listener, 0);
	if (rv != 0) {
		log_error("nng_listener_start failed: %s", nng_strerror(rv));
		nng_listener_close(srv->listener);
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	/* Probe: confirm listener is accepting before returning.
	 * Use pair1 poly (same type as server) to avoid pipe tracking issues. */
	for (int i = 0; i < 50; i++) {
		nng_socket probe;
		rv = nng_pair1_open_poly(&probe);
		if (rv != 0) break;
		rv = nng_dial(probe, srv->url, NULL, NNG_FLAG_NONBLOCK);
		if (rv == 0) {
			nng_socket_close(probe);
			break;
		}
		nng_socket_close(probe);
		poll(NULL, 0, 10);
	}

	srv->running = 1;
	if (pthread_create(&srv->recv_thread, NULL, recv_thread, srv) != 0) {
		srv->running = 0;
		nng_listener_close(srv->listener);
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		event_pipe_close(&srv->event_pipe);
		free(srv);
		return NULL;
	}

	log_info("ipc_server: listening on %s", srv->url);
	return srv;
}

/* pair1-poly: a bare nng_send has no target pipe and lands on an arbitrary
 * peer — with two bind clients OK_SURFACE reached the wrong app. Always
 * stamp the pipe on the message before sendmsg. */
static int send_via_pipe(ipc_server_t *srv, nng_pipe pipe,
    const void *data, size_t len)
{
	nng_msg *msg = NULL;
	int rv = nng_msg_alloc(&msg, len);
	if (rv != 0)
		return -rv;
	memcpy(nng_msg_body(msg), data, len);
	nng_msg_set_pipe(msg, pipe);
	rv = nng_sendmsg(srv->sock, msg, 0);
	if (rv != 0)
		nng_msg_free(msg);
	return rv == 0 ? 0 : -rv;
}

int ipc_server_send(ipc_server_t *srv, int client_handle,
    const void *data, size_t len)
{
	if (!srv)
		return -EINVAL;

	nng_mtx_lock(srv->map_lock);
	nng_pipe pipe = handle_map_find_pipe(srv, client_handle);
	nng_mtx_unlock(srv->map_lock);

	if (pipe.id == 0) {
		log_warn("ipc_server_send: no pipe for handle=%d (len=%zu)",
		         client_handle, len);
		return -EINVAL;
	}

	return send_via_pipe(srv, pipe, data, len);
}

int ipc_server_broadcast(ipc_server_t *srv, const void *data, size_t len)
{
	if (!srv)
		return -EINVAL;

	int first_rc = 0;
	nng_mtx_lock(srv->map_lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (srv->handles[i] == 0 || srv->pipes[i].id == 0)
			continue;
		int rc = send_via_pipe(srv, srv->pipes[i], data, len);
		if (rc != 0 && first_rc == 0)
			first_rc = rc;
	}
	nng_mtx_unlock(srv->map_lock);
	return first_rc;
}

int ipc_server_get_event_fd(const ipc_server_t *srv)
{
	if (!srv)
		return -1;
	return event_pipe_fd(&srv->event_pipe);
}

ipc_event_t *ipc_server_read_event(const ipc_server_t *srv)
{
	if (!srv)
		return NULL;
	ipc_event_t *evt = NULL;
	if (event_pipe_read((event_pipe_t *)&srv->event_pipe, &evt, sizeof(evt)) != 0)
		return NULL;
	return evt;
}

int ipc_server_get_peer_pid(ipc_server_t *srv, int client_handle, int *pid_out)
{
	return ipc_server_get_peer_cred(srv, client_handle, pid_out, NULL, NULL);
}

int ipc_server_get_peer_cred(ipc_server_t *srv, int client_handle,
    int *pid_out, int *uid_out, int *gid_out)
{
	if (!srv || (!pid_out && !uid_out && !gid_out))
		return -1;

	nng_mtx_lock(srv->map_lock);
	nng_pipe pipe = handle_map_find_pipe(srv, client_handle);
	nng_mtx_unlock(srv->map_lock);

	if (pipe.id == 0)
		return -1;

	int pid = 0, uid = 0, gid = 0;
	if (nng_pipe_get_int(pipe, NNG_OPT_PEER_PID, &pid) != 0)
		return -1;
	/* uid/gid: best-effort — some transports only expose pid. */
	nng_pipe_get_int(pipe, NNG_OPT_PEER_UID, &uid);
	nng_pipe_get_int(pipe, NNG_OPT_PEER_GID, &gid);

	if (pid_out) *pid_out = pid;
	if (uid_out) *uid_out = uid;
	if (gid_out) *gid_out = gid;
	return 0;
}

void ipc_server_destroy(ipc_server_t *srv)
{
	if (!srv)
		return;
	srv->running = 0;
	nng_socket_close(srv->sock);
	pthread_join(srv->recv_thread, NULL);
	/* Tidy-up: binder owns the unix path — leave no stale sock file. */
	if (srv->fs_path[0])
		unlink(srv->fs_path);
	nng_mtx_free(srv->map_lock);
	event_pipe_close(&srv->event_pipe);
	free(srv);
}
