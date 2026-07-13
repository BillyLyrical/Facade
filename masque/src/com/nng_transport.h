#ifndef MASQUE_NNG_TRANSPORT_H
#define MASQUE_NNG_TRANSPORT_H

#include "transport.h"

/* NNG transport — wraps existing ipc_server/ipc_client */
extern const masque_server_ops_t nng_server_ops;
extern const masque_client_ops_t nng_client_ops;

#endif /* MASQUE_NNG_TRANSPORT_H */
