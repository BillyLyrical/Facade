#include "ipc_client.h"
#include "../log.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <nng/nng.h>

#define IPC_URL_MAX 160

struct ipc_client {
	nng_socket  sock;
	int         event_pipe[2];
	pthread_t   recv_thread;
	int         running;
};

static void ignore_sigpipe(void)
{
	signal(SIGPIPE, SIG_IGN);
}

static void event_write(int fd, ipc_event_type_t type, const void *data,
    size_t len)
{
	ipc_event_t *evt = malloc(sizeof(*evt) + len);
	if (!evt)
		return;
	evt->type          = type;
	evt->client_handle = 0;
	evt->len           = len;
	if (data && len > 0)
		memcpy(evt->data, data, len);
	(void) write(fd, &evt, sizeof(evt));
}

static void *recv_thread(void *arg)
{
	ipc_client_t *cli = arg;

	ignore_sigpipe();

	while (cli->running) {
		nng_msg *msg = NULL;
		int      rv  = nng_recvmsg(cli->sock, &msg, 0);
		if (rv != 0)
			break;
		size_t len  = nng_msg_len(msg);
		void  *body = nng_msg_body(msg);
		event_write(cli->event_pipe[1], IPC_EVENT_MSG, body, len);
		log_ipc("client recv: len=%zu", len);
		nng_msg_free(msg);
	}

	event_write(cli->event_pipe[1], IPC_EVENT_DISCONNECT, NULL, 0);
	log_ipc("client disconnected");
	return NULL;
}

ipc_client_t *ipc_client_connect(const char *path)
{
	ignore_sigpipe();

	static int nng_inited = 0;
	if (!nng_inited) {
		nng_init(NULL);
		nng_inited = 1;
	}

	ipc_client_t *cli = calloc(1, sizeof(*cli));
	if (!cli)
		return NULL;

	cli->event_pipe[0] = -1;
	cli->event_pipe[1] = -1;

	if (pipe(cli->event_pipe) != 0) {
		free(cli);
		return NULL;
	}

	int 	rv = nng_pair1_open(&cli->sock);
	if (rv != 0) {
		log_error("nng_pair1_open failed: %s", nng_strerror(rv));
		close(cli->event_pipe[0]);
		close(cli->event_pipe[1]);
		free(cli);
		return NULL;
	}

	char url[IPC_URL_MAX];
	const char *p = path;
	if (strncmp(p, "unix://", 7) == 0) p += 7;
	snprintf(url, sizeof(url), "ipc://%s", p);

	rv = nng_dial(cli->sock, url, NULL, 0);
	if (rv != 0) {
		log_error("nng_dial to %s failed: %s", url, nng_strerror(rv));
		nng_socket_close(cli->sock);
		close(cli->event_pipe[0]);
		close(cli->event_pipe[1]);
		free(cli);
		return NULL;
	}

	cli->running = 1;
	if (pthread_create(&cli->recv_thread, NULL, recv_thread, cli) != 0) {
		log_error("pthread_create failed");
		cli->running = 0;
		nng_socket_close(cli->sock);
		close(cli->event_pipe[0]);
		close(cli->event_pipe[1]);
		free(cli);
		return NULL;
	}

	log_info("ipc client connected to %s", url);
	return cli;
}

int ipc_client_send(ipc_client_t *cli, const void *data, size_t len)
{
	if (!cli)
		return -EINVAL;
	int rv = nng_send(cli->sock, data, len, 0);
	if (rv == 0)
		log_ipc("client send: len=%zu", len);
	return rv == 0 ? 0 : -rv;
}

int ipc_client_get_event_fd(const ipc_client_t *cli)
{
	if (!cli)
		return -1;
	return cli->event_pipe[0];
}

ipc_event_t *ipc_client_read_event(const ipc_client_t *cli)
{
	if (!cli)
		return NULL;
	ipc_event_t *evt = NULL;
	if (read(cli->event_pipe[0], &evt, sizeof(evt)) != sizeof(evt))
		return NULL;
	return evt;
}

void ipc_client_destroy(ipc_client_t *cli)
{
	if (!cli)
		return;
	cli->running = 0;
	nng_socket_close(cli->sock);
	pthread_join(cli->recv_thread, NULL);
	close(cli->event_pipe[0]);
	close(cli->event_pipe[1]);
	free(cli);
}


