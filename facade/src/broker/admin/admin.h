#ifndef ADMIN_H
#define ADMIN_H

#include <stdint.h>
#include <stdlib.h>
#include "../facaded.h"
#include "../../com/message.h"

int admin_handle(facaded_t *m, int handle, uint8_t cmd,
                 const uint8_t *payload, uint16_t len);

/*
 * Host-side reply funnel. msg_send() lives in the lib (hidden under the
 * visibility gate); admin builds frames with the host copy of the
 * builders and ships them via facade_broker_send(). Consumes msg like
 * msg_send does.
 */
static inline int admin_send(facaded_t *m, int handle, msg_buf_t *msg) {
	int rc = facade_broker_send((facade_broker_t *)m, handle,
	                            msg->data, msg->len);
	free(msg->data);
	msg->data = NULL;
	msg->len = 0;
	return rc;
}

#endif
