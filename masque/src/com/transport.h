#ifndef MASQUE_TRANSPORT_H
#define MASQUE_TRANSPORT_H

#include "ipc.h"

/*
 * Transport abstraction for Masque IPC.
 *
 * Both NNG (local UDS) and QUIC (remote) carry the same wire protocol.
 * This interface lets masqued/select the right transport based on URI scheme:
 *   "unix://" → NNG
 *   "quic://" → picoquic
 */

typedef struct masque_transport masque_transport_t;

/* Server-side transport ops */
typedef struct {
	const char *scheme;  /* "unix" or "quic" */

	int  (*server_init)(masque_transport_t *t, const char *uri, int flags);
	int  (*server_send)(masque_transport_t *t, int client_handle,
	                    const void *data, size_t len);
	int  (*server_broadcast)(masque_transport_t *t, const void *data,
	                         size_t len);
	int  (*server_get_event_fd)(const masque_transport_t *t);
	ipc_event_t *(*server_read_event)(const masque_transport_t *t);
	int  (*server_get_peer_pid)(masque_transport_t *t, int client_handle,
	                            int *pid_out);
	void (*server_destroy)(masque_transport_t *t);
} masque_server_ops_t;

/* Client-side transport ops */
typedef struct {
	const char *scheme;  /* "unix" or "quic" */

	int  (*client_connect)(masque_transport_t *t, const char *uri);
	int  (*client_send)(masque_transport_t *t, const void *data, size_t len);
	int  (*client_get_event_fd)(const masque_transport_t *t);
	ipc_event_t *(*client_read_event)(const masque_transport_t *t);
	void (*client_destroy)(masque_transport_t *t);
} masque_client_ops_t;

/* Transport instance — subclassed by each transport */
struct masque_transport {
	const masque_server_ops_t *server_ops;
	const masque_client_ops_t *client_ops;
	void *ctx;  /* transport-specific state */
};

/* Resolve scheme from URI ("unix" or "quic") */
const char *transport_scheme(const char *uri);

/* Get transport for URI */
const masque_server_ops_t *transport_server_ops(const char *uri);
const masque_client_ops_t *transport_client_ops(const char *uri);

#endif /* MASQUE_TRANSPORT_H */
