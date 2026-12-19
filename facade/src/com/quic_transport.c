#include "quic_transport.h"
#include "socket.h"
#include "../log.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <picoquic.h>
#include <picoquic_packet_loop.h>
#include <picosocks.h>

#define MAX_CLIENTS   64
#define MAX_URI_LEN   256
#define ALPN          "facade"
#define LISTEN_PORT   4433
#define QUIC_BUF_SIZE 1536

/* --- Handle map: picoquic_cnx_t ↔ integer handle --- */

typedef struct {
	picoquic_cnx_t *cnx;
	int             handle;
	uint64_t        stream_id;  /* primary stream for this connection */
} quic_client_entry_t;

typedef struct {
	quic_client_entry_t entries[MAX_CLIENTS];
	int                 next_handle;
	pthread_mutex_t     lock;
} quic_handle_map_t;

static void handle_map_init(quic_handle_map_t *map)
{
	memset(map, 0, sizeof(*map));
	map->next_handle = 0;
	pthread_mutex_init(&map->lock, NULL);
}

static void handle_map_destroy(quic_handle_map_t *map)
{
	pthread_mutex_destroy(&map->lock);
}

static int handle_map_add(quic_handle_map_t *map, picoquic_cnx_t *cnx)
{
	pthread_mutex_lock(&map->lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (map->entries[i].cnx == NULL) {
			map->entries[i].cnx    = cnx;
			map->entries[i].handle = ++map->next_handle;
			map->entries[i].stream_id = 0;
			int h = map->entries[i].handle;
			pthread_mutex_unlock(&map->lock);
			return h;
		}
	}
	pthread_mutex_unlock(&map->lock);
	return 0;
}

static int handle_map_find(quic_handle_map_t *map, picoquic_cnx_t *cnx)
{
	pthread_mutex_lock(&map->lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (map->entries[i].cnx == cnx) {
			int h = map->entries[i].handle;
			pthread_mutex_unlock(&map->lock);
			return h;
		}
	}
	pthread_mutex_unlock(&map->lock);
	return 0;
}

static picoquic_cnx_t *handle_map_find_cnx(quic_handle_map_t *map, int handle)
{
	pthread_mutex_lock(&map->lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (map->entries[i].handle == handle) {
			picoquic_cnx_t *cnx = map->entries[i].cnx;
			pthread_mutex_unlock(&map->lock);
			return cnx;
		}
	}
	pthread_mutex_unlock(&map->lock);
	return NULL;
}

static void handle_map_remove(quic_handle_map_t *map, picoquic_cnx_t *cnx)
{
	pthread_mutex_lock(&map->lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (map->entries[i].cnx == cnx) {
			map->entries[i].cnx    = NULL;
			map->entries[i].handle = 0;
			map->entries[i].stream_id = 0;
			break;
		}
	}
	pthread_mutex_unlock(&map->lock);
}

static void handle_map_set_stream(quic_handle_map_t *map, picoquic_cnx_t *cnx,
    uint64_t stream_id)
{
	pthread_mutex_lock(&map->lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (map->entries[i].cnx == cnx) {
			map->entries[i].stream_id = stream_id;
			break;
		}
	}
	pthread_mutex_unlock(&map->lock);
}

/* --- Self-pipe event helpers --- */

/* Self-pipe carries an ipc_event_t* (same protocol as ipc_server/ipc_client).
 * Tricky: writing the struct by value made readers treat type/handle bytes as
 * a pointer (crash 0x100000001). Ownership transfers to the reader. */
static void event_write(event_pipe_t *ep, ipc_event_type_t type, int handle,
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
	event_pipe_write(ep, &evt, sizeof(evt));
}

/* --- Server context --- */

typedef struct {
	picoquic_quic_t   *quic;
	event_pipe_t       event_pipe;
	/* Threaded packet loop with wake pipe — add_to_stream from the
	 * broker thread must picoquic_wake_up_network_thread or select()
	 * can sleep up to delay_max (10s) with data already queued. */
	picoquic_network_thread_ctx_t *net_thread;
	picoquic_packet_loop_param_t  *param;
	int                running;
	int                port;           /* from URI — not LISTEN_PORT */
	quic_handle_map_t  map;
} quic_server_ctx_t;

static void quic_wake(quic_server_ctx_t *ctx)
{
	if (ctx->net_thread)
		picoquic_wake_up_network_thread(ctx->net_thread);
}

/* Server stream callback — called by picoquic for stream events */
static int server_stream_callback(picoquic_cnx_t *cnx, uint64_t stream_id,
    uint8_t *bytes, size_t length, picoquic_call_back_event_t event,
    void *callback_ctx, void *stream_ctx)
{
	quic_server_ctx_t *ctx = callback_ctx;
	(void) stream_ctx;

	switch (event) {
	case picoquic_callback_ready:
		/* Connection established — map it and notify consumer */
		{
			int h = handle_map_add(&ctx->map, cnx);
			if (h > 0) {
				/* Allocate a stream for this connection */
				uint64_t sid = picoquic_get_next_local_stream_id(cnx, 0);
				handle_map_set_stream(&ctx->map, cnx, sid);
				log_ipc("quic server: client connected, handle=%d stream=%lu", h, sid);
				event_write(&ctx->event_pipe, IPC_EVENT_CONNECT, h,
				    NULL, 0);
			}
		}
		break;

	case picoquic_callback_stream_data:
	case picoquic_callback_stream_fin:
		/* Data received on stream — forward to consumer */
		{
		int h = handle_map_find(&ctx->map, cnx);
		if (h > 0 && length > 0) {
			event_write(&ctx->event_pipe, IPC_EVENT_MSG, h,
			    bytes, length);
			log_ipc("quic server: recv handle=%d len=%zu",
			    h, length);
		}
		}
		break;

	case picoquic_callback_close:
	case picoquic_callback_application_close:
		/* Connection closed — unmap and notify consumer */
		{
		int h = handle_map_find(&ctx->map, cnx);
		handle_map_remove(&ctx->map, cnx);
		if (h > 0) {
			log_ipc("quic server: client disconnected, handle=%d", h);
			event_write(&ctx->event_pipe, IPC_EVENT_DISCONNECT,
			    h, NULL, 0);
		}
		}
		break;

	default:
		break;
	}
	return 0;
}

/* Packet loop callback — runs in background thread */
static int server_loop_callback(picoquic_quic_t *quic,
    picoquic_packet_loop_cb_enum cb_mode, void *callback_ctx,
    void *callback_arg)
{
	quic_server_ctx_t *ctx = callback_ctx;
	(void) quic;
	(void) callback_arg;

	switch (cb_mode) {
	case picoquic_packet_loop_ready:
		log_ipc("quic server: packet loop ready");
		break;
	case picoquic_packet_loop_wake_up:
		/* Cross-thread send queued data — just re-enter the loop. */
		break;
	case picoquic_packet_loop_after_receive:
	case picoquic_packet_loop_after_send:
		/* Nothing to do — picoquic handles I/O */
		break;
	default:
		break;
	}

	/* Check if we should stop */
	if (!ctx->running)
		return PICOQUIC_NO_ERROR_TERMINATE_PACKET_LOOP;

	return 0;
}

/* Parse "quic://host:port" → port number (default 4433) */
static int parse_quic_uri(const char *uri, char *host, size_t host_len,
    int *port)
{
	const char *p = uri;
	if (strncmp(p, "quic://", 7) == 0)
		p += 7;

	/* Extract host */
	const char *colon = strchr(p, ':');
	if (colon) {
		size_t hlen = colon - p;
		if (hlen >= host_len)
			return -1;
		memcpy(host, p, hlen);
		host[hlen] = '\0';
		*port = atoi(colon + 1);
	} else {
		/* No port — use default */
		size_t hlen = strlen(p);
		if (hlen >= host_len)
			return -1;
		memcpy(host, p, hlen);
		host[hlen] = '\0';
		*port = LISTEN_PORT;
	}
	return 0;
}

/* --- Server ops --- */

static int quic_server_init(facade_transport_t *t, const char *uri, int flags)
{
	(void) flags;

	quic_server_ctx_t *ctx = calloc(1, sizeof(*ctx));
	if (!ctx)
		return -1;

	t->ctx = ctx;

	/* Parse URI */
	char host[MAX_URI_LEN];
	int  port = LISTEN_PORT;
	if (parse_quic_uri(uri, host, sizeof(host), &port) < 0) {
		log_error("quic server: invalid URI %s", uri);
		free(ctx);
		return -1;
	}
	ctx->port = port;

	/* Create self-pipe */
	if (event_pipe_init(&ctx->event_pipe) != 0) {
		free(ctx);
		t->ctx = NULL;
		return -1;
	}

	/* Init handle map */
	handle_map_init(&ctx->map);

	/* Create QUIC context */
	const char *cert = getenv("FACADE_QUIC_CERT");
	const char *key  = getenv("FACADE_QUIC_KEY");

	ctx->quic = picoquic_create(
	    MAX_CLIENTS,        /* max_connections */
	    cert,               /* cert_file (NULL = self-signed) */
	    key,                /* key_file */
	    NULL,               /* cert_root_file_name */
	    ALPN,               /* default_alpn */
	    server_stream_callback,
	    ctx,                /* callback_ctx */
	    NULL,               /* cnx_id_callback */
	    NULL,               /* cnx_id_callback_data */
	    NULL,               /* reset_seed */
	    picoquic_current_time(),
	    NULL,               /* p_simulated_time */
	    NULL,               /* ticket_file_name */
	    NULL,               /* ticket_encryption_key */
	    0);                 /* ticket_encryption_key_length */

	if (!ctx->quic) {
		log_error("quic server: picoquic_create failed");
		event_pipe_close(&ctx->event_pipe);
		free(ctx);
		return -1;
	}

	/* Demo peer link is mostly idle between frames — picoquic's default
	 * 30s idle timeout drops a healthy HELLO'd peer mid-session. */
	picoquic_set_default_idle_timeout(ctx->quic, 600000); /* 10 min */

	/* Threaded loop with wake pipe (not bare picoquic_packet_loop —
	 * that path has no wake, so add_to_stream waits up to delay_max). */
	ctx->running = 1;
	ctx->param = calloc(1, sizeof(*ctx->param));
	if (!ctx->param) {
		picoquic_free(ctx->quic);
		event_pipe_close(&ctx->event_pipe);
		handle_map_destroy(&ctx->map);
		free(ctx);
		return -1;
	}
	ctx->param->local_port = (uint16_t)port;
	ctx->param->local_af = AF_INET;
	int tret = 0;
	ctx->net_thread = picoquic_start_network_thread(
	    ctx->quic, ctx->param, server_loop_callback, ctx, &tret);
	if (!ctx->net_thread) {
		log_error("quic server: start_network_thread failed (%d)", tret);
		free(ctx->param);
		picoquic_free(ctx->quic);
		event_pipe_close(&ctx->event_pipe);
		handle_map_destroy(&ctx->map);
		free(ctx);
		return -1;
	}

	log_info("quic server listening on %s (port %d)", uri, port);
	return 0;
}

static int quic_server_send(facade_transport_t *t, int client_handle,
    const void *data, size_t len)
{
	quic_server_ctx_t *ctx = t->ctx;
	if (!ctx)
		return -EINVAL;

	picoquic_cnx_t *cnx = handle_map_find_cnx(&ctx->map, client_handle);
	if (!cnx)
		return -EINVAL;

	/* Find the stream for this connection */
	uint64_t stream_id = 0;
	pthread_mutex_lock(&ctx->map.lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (ctx->map.entries[i].handle == client_handle) {
			stream_id = ctx->map.entries[i].stream_id;
			break;
		}
	}
	pthread_mutex_unlock(&ctx->map.lock);

	if (stream_id == 0)
		return -EINVAL;

	/* Queue data on the stream */
	int rv = picoquic_add_to_stream(cnx, stream_id, data, len, 0);
	if (rv != 0)
		return -rv;
	quic_wake(ctx);

	log_ipc("quic server: send handle=%d len=%zu", client_handle, len);
	return 0;
}

static int quic_server_broadcast(facade_transport_t *t, const void *data,
    size_t len)
{
	quic_server_ctx_t *ctx = t->ctx;
	if (!ctx)
		return -EINVAL;

	int sent = 0;
	pthread_mutex_lock(&ctx->map.lock);
	for (int i = 0; i < MAX_CLIENTS; i++) {
		if (ctx->map.entries[i].cnx && ctx->map.entries[i].stream_id) {
			int rv = picoquic_add_to_stream(
			    ctx->map.entries[i].cnx,
			    ctx->map.entries[i].stream_id,
			    data, len, 0);
			if (rv == 0)
				sent++;
		}
	}
	pthread_mutex_unlock(&ctx->map.lock);
	if (sent > 0)
		quic_wake(ctx);

	return sent > 0 ? 0 : -1;
}

static int quic_server_get_event_fd(const facade_transport_t *t)
{
	const quic_server_ctx_t *ctx = t->ctx;
	return ctx ? event_pipe_fd(&ctx->event_pipe) : -1;
}

static ipc_event_t *quic_server_read_event(const facade_transport_t *t)
{
	const quic_server_ctx_t *ctx = t->ctx;
	if (!ctx)
		return NULL;

	ipc_event_t *evt = NULL;
	if (event_pipe_read((event_pipe_t *)&ctx->event_pipe, &evt, sizeof(evt)) != 0)
		return NULL;
	return evt;
}

static int quic_server_get_peer_pid(facade_transport_t *t, int client_handle,
    int *pid_out)
{
	/* QUIC doesn't provide peer PID — remote connections */
	(void) t;
	(void) client_handle;
	(void) pid_out;
	return -1;
}

static void quic_server_destroy(facade_transport_t *t)
{
	quic_server_ctx_t *ctx = t->ctx;
	if (!ctx)
		return;

	ctx->running = 0;
	if (ctx->net_thread) {
		picoquic_delete_network_thread(ctx->net_thread);
		ctx->net_thread = NULL;
	}
	free(ctx->param);
	picoquic_free(ctx->quic);
	handle_map_destroy(&ctx->map);
	event_pipe_close(&ctx->event_pipe);
	free(ctx);
	t->ctx = NULL;
}

const facade_server_ops_t quic_server_ops = {
	.scheme            = "quic",
	.server_init       = quic_server_init,
	.server_send       = quic_server_send,
	.server_broadcast  = quic_server_broadcast,
	.server_get_event_fd = quic_server_get_event_fd,
	.server_read_event = quic_server_read_event,
	.server_get_peer_pid = quic_server_get_peer_pid,
	.server_destroy    = quic_server_destroy,
};

/* --- Client context --- */

typedef struct {
	picoquic_quic_t *quic;
	picoquic_cnx_t  *cnx;
	uint64_t         stream_id;
	event_pipe_t     event_pipe;
	picoquic_network_thread_ctx_t *net_thread;
	picoquic_packet_loop_param_t  *param;
	int              running;
} quic_client_ctx_t;

static void client_wake(quic_client_ctx_t *ctx)
{
	if (ctx->net_thread)
		picoquic_wake_up_network_thread(ctx->net_thread);
}

/* Client stream callback */
static int client_stream_callback(picoquic_cnx_t *cnx, uint64_t stream_id,
    uint8_t *bytes, size_t length, picoquic_call_back_event_t event,
    void *callback_ctx, void *stream_ctx)
{
	quic_client_ctx_t *ctx = callback_ctx;
	(void) cnx;
	(void) stream_ctx;

	switch (event) {
	case picoquic_callback_ready:
		/* Connection ready */
		ctx->stream_id = stream_id;
		log_ipc("quic client: connected, stream=%lu", stream_id);
		event_write(&ctx->event_pipe, IPC_EVENT_CONNECT, 0, NULL, 0);
		break;

	case picoquic_callback_stream_data:
	case picoquic_callback_stream_fin:
		/* Data received */
		if (length > 0) {
			event_write(&ctx->event_pipe, IPC_EVENT_MSG, 0,
			    bytes, length);
			log_ipc("quic client: recv len=%zu", length);
		}
		break;

	case picoquic_callback_close:
	case picoquic_callback_application_close:
		/* Connection closed */
		log_ipc("quic client: disconnected");
		event_write(&ctx->event_pipe, IPC_EVENT_DISCONNECT, 0,
		    NULL, 0);
		break;

	default:
		break;
	}
	return 0;
}

/* Client packet loop callback */
static int client_loop_callback(picoquic_quic_t *quic,
    picoquic_packet_loop_cb_enum cb_mode, void *callback_ctx,
    void *callback_arg)
{
	quic_client_ctx_t *ctx = callback_ctx;
	(void) quic;
	(void) callback_arg;

	switch (cb_mode) {
	case picoquic_packet_loop_ready:
		log_ipc("quic client: packet loop ready");
		break;
	case picoquic_packet_loop_wake_up:
		/* Cross-thread send queued data — just re-enter the loop. */
		break;
	default:
		break;
	}

	if (!ctx->running)
		return PICOQUIC_NO_ERROR_TERMINATE_PACKET_LOOP;

	return 0;
}

/* --- Client ops --- */

static int quic_client_connect(facade_transport_t *t, const char *uri)
{
	quic_client_ctx_t *ctx = calloc(1, sizeof(*ctx));
	if (!ctx)
		return -1;

	t->ctx = ctx;

	/* Parse URI */
	char host[MAX_URI_LEN];
	int  port = LISTEN_PORT;
	if (parse_quic_uri(uri, host, sizeof(host), &port) < 0) {
		log_error("quic client: invalid URI %s", uri);
		free(ctx);
		t->ctx = NULL; /* never leave a dangling ctx for redial */
		return -1;
	}

	/* Create self-pipe */
	if (event_pipe_init(&ctx->event_pipe) != 0) {
		free(ctx);
		t->ctx = NULL;
		return -1;
	}

	/* Create QUIC context */
	ctx->quic = picoquic_create(
	    1,                  /* max_connections (client = 1) */
	    NULL,               /* cert_file */
	    NULL,               /* key_file */
	    NULL,               /* cert_root_file_name */
	    ALPN,               /* default_alpn */
	    client_stream_callback,
	    ctx,                /* callback_ctx */
	    NULL,               /* cnx_id_callback */
	    NULL,               /* cnx_id_callback_data */
	    NULL,               /* reset_seed */
	    picoquic_current_time(),
	    NULL,               /* p_simulated_time */
	    NULL,               /* ticket_file_name */
	    NULL,               /* ticket_encryption_key */
	    0);

	if (!ctx->quic) {
		log_error("quic client: picoquic_create failed");
		event_pipe_close(&ctx->event_pipe);
		free(ctx);
		t->ctx = NULL;
		return -1;
	}

	/* Match server: idle peer link must survive quiet periods (see server). */
	picoquic_set_default_idle_timeout(ctx->quic, 600000); /* 10 min */

	/* Create connection */
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
		/* Try localhost as fallback */
		inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
	}

	ctx->cnx = picoquic_create_client_cnx(
	    ctx->quic,
	    (struct sockaddr *) &addr,
	    picoquic_current_time(),
	    0,                  /* preferred_version */
	    host,               /* SNI */
	    ALPN,               /* ALPN */
	    client_stream_callback,
	    ctx);

	if (!ctx->cnx) {
		log_error("quic client: picoquic_create_client_cnx failed");
		picoquic_free(ctx->quic);
		event_pipe_close(&ctx->event_pipe);
		free(ctx);
		t->ctx = NULL;
		return -1;
	}

	/* Threaded loop with wake pipe — same as server (see quic_wake). */
	ctx->running = 1;
	ctx->param = calloc(1, sizeof(*ctx->param));
	if (!ctx->param) {
		picoquic_close(ctx->cnx, 0);
		picoquic_free(ctx->quic);
		event_pipe_close(&ctx->event_pipe);
		free(ctx);
		t->ctx = NULL;
		return -1;
	}
	ctx->param->local_port = 0;
	ctx->param->local_af = AF_INET;
	int tret = 0;
	ctx->net_thread = picoquic_start_network_thread(
	    ctx->quic, ctx->param, client_loop_callback, ctx, &tret);
	if (!ctx->net_thread) {
		log_error("quic client: start_network_thread failed (%d)", tret);
		free(ctx->param);
		picoquic_close(ctx->cnx, 0);
		picoquic_free(ctx->quic);
		event_pipe_close(&ctx->event_pipe);
		free(ctx);
		t->ctx = NULL;
		return -1;
	}

	log_info("quic client connecting to %s", uri);
	return 0;
}

static int quic_client_send(facade_transport_t *t, const void *data, size_t len)
{
	quic_client_ctx_t *ctx = t->ctx;
	if (!ctx || !ctx->cnx)
		return -EINVAL;

	if (ctx->stream_id == 0) {
		/* Connection not ready yet — queue on stream 0 */
		ctx->stream_id = picoquic_get_next_local_stream_id(ctx->cnx, 0);
	}

	int rv = picoquic_add_to_stream(ctx->cnx, ctx->stream_id, data, len, 0);
	if (rv != 0)
		return -rv;
	client_wake(ctx);

	log_ipc("quic client: send len=%zu", len);
	return 0;
}

static int quic_client_get_event_fd(const facade_transport_t *t)
{
	const quic_client_ctx_t *ctx = t->ctx;
	return ctx ? event_pipe_fd(&ctx->event_pipe) : -1;
}

static ipc_event_t *quic_client_read_event(const facade_transport_t *t)
{
	const quic_client_ctx_t *ctx = t->ctx;
	if (!ctx)
		return NULL;

	ipc_event_t *evt = NULL;
	if (event_pipe_read((event_pipe_t *)&ctx->event_pipe, &evt, sizeof(evt)) != 0)
		return NULL;
	return evt;
}

static void quic_client_destroy(facade_transport_t *t)
{
	quic_client_ctx_t *ctx = t->ctx;
	if (!ctx)
		return;

	ctx->running = 0;
	if (ctx->cnx)
		picoquic_close(ctx->cnx, 0);
	if (ctx->net_thread) {
		picoquic_delete_network_thread(ctx->net_thread);
		ctx->net_thread = NULL;
	}
	free(ctx->param);
	if (ctx->quic)
		picoquic_free(ctx->quic);
	event_pipe_close(&ctx->event_pipe);
	free(ctx);
	t->ctx = NULL;
}

const facade_client_ops_t quic_client_ops = {
	.scheme            = "quic",
	.client_connect    = quic_client_connect,
	.client_send       = quic_client_send,
	.client_get_event_fd = quic_client_get_event_fd,
	.client_read_event = quic_client_read_event,
	.client_destroy    = quic_client_destroy,
};
