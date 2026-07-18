#ifndef IPC_CLIENT_H
#define IPC_CLIENT_H

#include "ipc.h"

typedef struct ipc_client ipc_client_t;

ipc_client_t *ipc_client_connect(const char *path);
int           ipc_client_send(ipc_client_t *cli, const void *data, size_t len);
int           ipc_client_get_event_fd(const ipc_client_t *cli);
ipc_event_t  *ipc_client_read_event(const ipc_client_t *cli);
void          ipc_client_destroy(ipc_client_t *cli);

#endif
