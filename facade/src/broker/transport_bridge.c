/* transport_bridge.c */
/* Export transport_register to hosts that link QUIC into their exe.
 * libipc.a is hidden inside libfacade-broker (--exclude-libs); without
 * this bridge, facaded's main would register into a private copy (or
 * fail to link) while facaded_start reads the .so's empty table. */

#include "../com/transport.h"
#include "broker.h"

FACADE_API void facade_broker_register_transport(const facade_server_ops_t *s,
                                                 const facade_client_ops_t *c)
{
	transport_register(s, c);
}
