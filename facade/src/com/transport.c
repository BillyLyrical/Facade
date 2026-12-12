#include "transport.h"
#include <string.h>

/*
 * Transport registry: NNG is compiled in; other transports (QUIC) are
 * REGISTERED by the host that links them (transport_register). Keeping
 * QUIC out of this table's static refs is what lets libipc.a be embedded
 * in shared libraries — picoquic's static archives are not PIC, so a .so
 * that hard-references quic_server_ops cannot link. bind/face/broker all
 * embed this file the same way.
 */

/* Forward declarations for NNG transport (existing ipc_server/ipc_client) */
extern const facade_server_ops_t nng_server_ops;
extern const facade_client_ops_t nng_client_ops;

#define TRANSPORT_MAX 8

static const facade_server_ops_t *server_transports[TRANSPORT_MAX];
static const facade_client_ops_t *client_transports[TRANSPORT_MAX];
static int server_count;
static int client_count;

void transport_register(const facade_server_ops_t *s, const facade_client_ops_t *c)
{
	if (s && server_count < TRANSPORT_MAX)
		server_transports[server_count++] = s;
	if (c && client_count < TRANSPORT_MAX)
		client_transports[client_count++] = c;
}

const char *transport_scheme(const char *uri)
{
	if (strncmp(uri, "unix://", 7) == 0)
		return "unix";
	if (strncmp(uri, "quic://", 7) == 0)
		return "quic";
	return NULL;
}

const facade_server_ops_t *transport_server_ops(const char *uri)
{
	const char *scheme = transport_scheme(uri);
	if (!scheme)
		return NULL;

	/* NNG first (compiled in), then host-registered transports. */
	if (strcmp(nng_server_ops.scheme, scheme) == 0)
		return &nng_server_ops;
	for (int i = 0; i < server_count; i++) {
		if (strcmp(server_transports[i]->scheme, scheme) == 0)
			return server_transports[i];
	}
	return NULL;
}

const facade_client_ops_t *transport_client_ops(const char *uri)
{
	const char *scheme = transport_scheme(uri);
	if (!scheme)
		return NULL;

	if (strcmp(nng_client_ops.scheme, scheme) == 0)
		return &nng_client_ops;
	for (int i = 0; i < client_count; i++) {
		if (strcmp(client_transports[i]->scheme, scheme) == 0)
			return client_transports[i];
	}
	return NULL;
}
