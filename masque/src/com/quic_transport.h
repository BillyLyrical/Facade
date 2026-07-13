#ifndef MASQUE_QUIC_TRANSPORT_H
#define MASQUE_QUIC_TRANSPORT_H

#include "transport.h"

/* QUIC transport — wraps picoquic */
extern const masque_server_ops_t quic_server_ops;
extern const masque_client_ops_t quic_client_ops;

#endif /* MASQUE_QUIC_TRANSPORT_H */
