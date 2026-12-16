#ifndef FACADE_TRANSPORT_H
#define FACADE_TRANSPORT_H

#include "ipc.h"

/*
 * Transport abstraction for Facade IPC.
 *
 * Both NNG (local UDS) and QUIC (remote) carry the same wire protocol.
 * This interface lets facaded/select the right transport based on URI scheme:
 *   "unix://" → NNG
 *   "quic://" → picoquic
 */

typedef struct facade_transport facade_transport_t;

/* Server-side transport ops */
typedef struct {
	const char *scheme;  /* "unix" or "quic" */

	int  (*server_init)(facade_transport_t *t, const char *uri, int flags);
	int  (*server_send)(facade_transport_t *t, int client_handle,
	                    const void *data, size_t len);
	int  (*server_broadcast)(facade_transport_t *t, const void *data,
	                         size_t len);
	int  (*server_get_event_fd)(const facade_transport_t *t);
	ipc_event_t *(*server_read_event)(const facade_transport_t *t);
	int  (*server_get_peer_pid)(facade_transport_t *t, int client_handle,
	                            int *pid_out);
	void (*server_destroy)(facade_transport_t *t);
} facade_server_ops_t;

/* Client-side transport ops */
typedef struct {
	const char *scheme;  /* "unix" or "quic" */

	int  (*client_connect)(facade_transport_t *t, const char *uri);
	int  (*client_send)(facade_transport_t *t, const void *data, size_t len);
	int  (*client_get_event_fd)(const facade_transport_t *t);
	ipc_event_t *(*client_read_event)(const facade_transport_t *t);
	void (*client_destroy)(facade_transport_t *t);
} facade_client_ops_t;

/* Transport instance — subclassed by each transport */
struct facade_transport {
	const facade_server_ops_t *server_ops;
	const facade_client_ops_t *client_ops;
	void *ctx;  /* transport-specific state */
};

/* Resolve scheme from URI ("unix" or "quic") */
const char *transport_scheme(const char *uri);

/* Get transport for URI */
const facade_server_ops_t *transport_server_ops(const char *uri);
const facade_client_ops_t *transport_client_ops(const char *uri);

/*
 * Register an additional transport (e.g. QUIC). The host that links the
 * transport's implementation calls this at startup; either side may be
 * NULL. NNG is always available and must not be registered.
 */
void transport_register(const facade_server_ops_t *s, const facade_client_ops_t *c);

/*
 * Host → mechanism bridge for transport_register. libipc.a is embedded
 * in libfacade-broker with --exclude-libs, so transport_register is not
 * in the .so dynsym. facaded's exe must still register QUIC into the
 * SAME table facaded_start reads via transport_server_ops — call this.
 * Implemented in broker/transport_bridge.c (FACADE_API).
 */
void facade_broker_register_transport(const facade_server_ops_t *s,
                                      const facade_client_ops_t *c);

#endif /* FACADE_TRANSPORT_H */
