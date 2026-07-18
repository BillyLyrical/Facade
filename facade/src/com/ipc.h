#ifndef IPC_H
#define IPC_H

#include <stddef.h>

typedef enum {
	IPC_EVENT_MSG,
	IPC_EVENT_CONNECT,
	IPC_EVENT_DISCONNECT,
} ipc_event_type_t;

typedef struct ipc_event {
	ipc_event_type_t type;
	int              client_handle;
	size_t           len;
	char             data[];
} ipc_event_t;

void        ipc_event_free(ipc_event_t *evt);
const char *ipc_err_str(int err);

#endif
