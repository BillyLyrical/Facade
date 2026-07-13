#include "transport.h"
#include <string.h>

/* Forward declarations for NNG transport (existing ipc_server/ipc_client) */
extern const masque_server_ops_t nng_server_ops;
extern const masque_client_ops_t nng_client_ops;

/* Forward declarations for QUIC transport */
extern const masque_server_ops_t quic_server_ops;
extern const masque_client_ops_t quic_client_ops;

static const masque_server_ops_t *server_transports[] = {
	&nng_server_ops,
	&quic_server_ops,
	NULL
};

static const masque_client_ops_t *client_transports[] = {
	&nng_client_ops,
	&quic_client_ops,
	NULL
};

const char *transport_scheme(const char *uri)
{
	if (strncmp(uri, "unix://", 7) == 0)
		return "unix";
	if (strncmp(uri, "quic://", 7) == 0)
		return "quic";
	return NULL;
}

const masque_server_ops_t *transport_server_ops(const char *uri)
{
	const char *scheme = transport_scheme(uri);
	if (!scheme)
		return NULL;

	for (int i = 0; server_transports[i]; i++) {
		if (strcmp(server_transports[i]->scheme, scheme) == 0)
			return server_transports[i];
	}
	return NULL;
}

const masque_client_ops_t *transport_client_ops(const char *uri)
{
	const char *scheme = transport_scheme(uri);
	if (!scheme)
		return NULL;

	for (int i = 0; client_transports[i]; i++) {
		if (strcmp(client_transports[i]->scheme, scheme) == 0)
			return client_transports[i];
	}
	return NULL;
}
