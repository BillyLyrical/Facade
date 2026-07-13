#include "nng_transport.h"
#include "ipc_server.h"
#include "ipc_client.h"

#include <stdlib.h>

/* Server ops */
static int nng_server_init(masque_transport_t *t, const char *uri, int flags)
{
	ipc_server_t *srv = ipc_server_init(uri, flags);
	if (!srv)
		return -1;
	t->ctx = srv;
	return 0;
}

static int nng_server_send(masque_transport_t *t, int client_handle,
    const void *data, size_t len)
{
	return ipc_server_send(t->ctx, client_handle, data, len);
}

static int nng_server_broadcast(masque_transport_t *t, const void *data,
    size_t len)
{
	return ipc_server_broadcast(t->ctx, data, len);
}

static int nng_server_get_event_fd(const masque_transport_t *t)
{
	return ipc_server_get_event_fd(t->ctx);
}

static ipc_event_t *nng_server_read_event(const masque_transport_t *t)
{
	return ipc_server_read_event(t->ctx);
}

static int nng_server_get_peer_pid(masque_transport_t *t, int client_handle,
    int *pid_out)
{
	return ipc_server_get_peer_pid(t->ctx, client_handle, pid_out);
}

static void nng_server_destroy(masque_transport_t *t)
{
	ipc_server_destroy(t->ctx);
	t->ctx = NULL;
}

const masque_server_ops_t nng_server_ops = {
	.scheme            = "unix",
	.server_init       = nng_server_init,
	.server_send       = nng_server_send,
	.server_broadcast  = nng_server_broadcast,
	.server_get_event_fd = nng_server_get_event_fd,
	.server_read_event = nng_server_read_event,
	.server_get_peer_pid = nng_server_get_peer_pid,
	.server_destroy    = nng_server_destroy,
};

/* Client ops */
static int nng_client_connect(masque_transport_t *t, const char *uri)
{
	ipc_client_t *cli = ipc_client_connect(uri);
	if (!cli)
		return -1;
	t->ctx = cli;
	return 0;
}

static int nng_client_send(masque_transport_t *t, const void *data, size_t len)
{
	return ipc_client_send(t->ctx, data, len);
}

static int nng_client_get_event_fd(const masque_transport_t *t)
{
	return ipc_client_get_event_fd(t->ctx);
}

static ipc_event_t *nng_client_read_event(const masque_transport_t *t)
{
	return ipc_client_read_event(t->ctx);
}

static void nng_client_destroy(masque_transport_t *t)
{
	ipc_client_destroy(t->ctx);
	t->ctx = NULL;
}

const masque_client_ops_t nng_client_ops = {
	.scheme            = "unix",
	.client_connect    = nng_client_connect,
	.client_send       = nng_client_send,
	.client_get_event_fd = nng_client_get_event_fd,
	.client_read_event = nng_client_read_event,
	.client_destroy    = nng_client_destroy,
};
