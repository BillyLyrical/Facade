#include "ipc_server.h"
#include "../log.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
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
	int          event_pipe[2];
	pthread_t    recv_thread;
	int          running;
	nng_mtx     *map_lock;
	nng_pipe     pipes[MAX_CLIENTS];
	int          handles[MAX_CLIENTS];
	int          next_handle;
};

static void ignore_sigpipe(void)
{
	signal(SIGPIPE, SIG_IGN);
}

static void event_write(int fd, ipc_event_type_t type, int handle,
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
	(void) write(fd, &evt, sizeof(evt));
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
			event_write(srv->event_pipe[1], IPC_EVENT_CONNECT, h, NULL, 0);
		}
	} else if (ev == NNG_PIPE_EV_REM_POST) {
		int h = handle_map_find(srv, pipe);
		handle_map_remove(srv, pipe);
		log_warn("server pipe_remove: handle=%d pipe=%d (mapped=%d)", h, pipe.id, h);
		if (h > 0) {
			event_write(srv->event_pipe[1], IPC_EVENT_DISCONNECT, h, NULL, 0);
		}
	}

	nng_mtx_unlock(srv->map_lock);
}

static void *recv_thread(void *arg)
{
	ipc_server_t *srv = arg;

	ignore_sigpipe();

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
			event_write(srv->event_pipe[1], IPC_EVENT_MSG, h, body, len);
		log_ipc("server recv: handle=%d len=%zu", h, len);

		nng_msg_free(msg);
	}

	return NULL;
}

ipc_server_t *ipc_server_init(const char *path, int flags)
{
	(void) flags;
	ignore_sigpipe();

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

	snprintf(srv->url, sizeof(srv->url), "ipc://%s", p);

	srv->event_pipe[0] = -1;
	srv->event_pipe[1] = -1;

	if (pipe(srv->event_pipe) != 0) {
		free(srv);
		return NULL;
	}

	if (nng_mtx_alloc(&srv->map_lock) != 0) {
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	int rv = nng_pair1_open_poly(&srv->sock);
	if (rv != 0) {
		log_error("nng_pair1_open_poly failed: %s", nng_strerror(rv));
		nng_mtx_free(srv->map_lock);
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	rv = nng_pipe_notify(srv->sock, NNG_PIPE_EV_ADD_POST, pipe_notify_cb, srv);
	if (rv != 0) {
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	rv = nng_pipe_notify(srv->sock, NNG_PIPE_EV_REM_POST, pipe_notify_cb, srv);
	if (rv != 0) {
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	rv = nng_listener_create(&srv->listener, srv->sock, srv->url);
	if (rv != 0) {
		log_error("nng_listener_create failed: %s", nng_strerror(rv));
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	rv = nng_listener_start(srv->listener, 0);
	if (rv != 0) {
		log_error("nng_listener_start failed: %s", nng_strerror(rv));
		nng_listener_close(srv->listener);
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	srv->running = 1;
	if (pthread_create(&srv->recv_thread, NULL, recv_thread, srv) != 0) {
		srv->running = 0;
		nng_listener_close(srv->listener);
		nng_socket_close(srv->sock);
		nng_mtx_free(srv->map_lock);
		close(srv->event_pipe[0]);
		close(srv->event_pipe[1]);
		free(srv);
		return NULL;
	}

	log_info("ipc server listening on %s", srv->url);
	return srv;
}

int ipc_server_send(ipc_server_t *srv, int client_handle, const void *data,
    size_t len)
{
	if (!srv)
		return -EINVAL;

	nng_mtx_lock(srv->map_lock);
	nng_pipe pipe = handle_map_find_pipe(srv, client_handle);
	nng_mtx_unlock(srv->map_lock);

	if (pipe.id == 0)
		return -EINVAL;

	nng_msg *msg = NULL;
	int      rv  = nng_msg_alloc(&msg, len);
	if (rv != 0)
		return -rv;

	memcpy(nng_msg_body(msg), data, len);
	nng_msg_set_pipe(msg, pipe);

	rv = nng_sendmsg(srv->sock, msg, 0);
	if (rv != 0) {
		nng_msg_free(msg);
		return -rv;
	}
	log_ipc("server send: handle=%d len=%zu", client_handle, len);
	return 0;
}

int ipc_server_broadcast(ipc_server_t *srv, const void *data, size_t len)
{
	if (!srv)
		return -EINVAL;
	int rv = nng_send(srv->sock, data, len, 0);
	return rv == 0 ? 0 : -rv;
}

int ipc_server_get_event_fd(const ipc_server_t *srv)
{
	if (!srv)
		return -1;
	return srv->event_pipe[0];
}

ipc_event_t *ipc_server_read_event(const ipc_server_t *srv)
{
	if (!srv)
		return NULL;
	ipc_event_t *evt = NULL;
	if (read(srv->event_pipe[0], &evt, sizeof(evt)) != sizeof(evt))
		return NULL;
	return evt;
}

int ipc_server_get_peer_pid(ipc_server_t *srv, int client_handle, int *pid_out)
{
	if (!srv || !pid_out)
		return -1;

	nng_mtx_lock(srv->map_lock);
	nng_pipe pipe = handle_map_find_pipe(srv, client_handle);
	nng_mtx_unlock(srv->map_lock);

	if (pipe.id == 0)
		return -1;

	int pid = 0;
	int rv = nng_pipe_get_int(pipe, NNG_OPT_PEER_PID, &pid);
	if (rv != 0)
		return -1;

	*pid_out = pid;
	return 0;
}

void ipc_server_destroy(ipc_server_t *srv)
{
	if (!srv)
		return;
	srv->running = 0;
	nng_socket_close(srv->sock);
	pthread_join(srv->recv_thread, NULL);
	nng_mtx_free(srv->map_lock);
	close(srv->event_pipe[0]);
	close(srv->event_pipe[1]);
	free(srv);
}


