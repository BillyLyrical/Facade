#ifndef FACADE_NNG_TRANSPORT_H
#define FACADE_NNG_TRANSPORT_H

#include "transport.h"

/* NNG transport — wraps existing ipc_server/ipc_client */
extern const facade_server_ops_t nng_server_ops;
extern const facade_client_ops_t nng_client_ops;

#endif /* FACADE_NNG_TRANSPORT_H */
