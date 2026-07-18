#ifndef FACADE_QUIC_TRANSPORT_H
#define FACADE_QUIC_TRANSPORT_H

#include "transport.h"

/* QUIC transport — wraps picoquic */
extern const facade_server_ops_t quic_server_ops;
extern const facade_client_ops_t quic_client_ops;

#endif /* FACADE_QUIC_TRANSPORT_H */
