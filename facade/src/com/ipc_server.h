#ifndef IPC_SERVER_H
#define IPC_SERVER_H

#include "ipc.h"

typedef struct ipc_server ipc_server_t;

ipc_server_t *ipc_server_init(const char *path, int flags);
int           ipc_server_send(ipc_server_t *srv, int client_handle,
    const void *data, size_t len);
int           ipc_server_broadcast(ipc_server_t *srv, const void *data,
    size_t len);
int           ipc_server_get_event_fd(const ipc_server_t *srv);
ipc_event_t  *ipc_server_read_event(const ipc_server_t *srv);
/* Get peer PID for a connected client (via SO_PEERCRED). Returns 0 on success. */
int           ipc_server_get_peer_pid(ipc_server_t *srv, int client_handle,
    int *pid_out);
/* Full peer cred (pid/uid/gid) via nng IPC SO_PEERCRED. Any out pointer may
 * be NULL. Returns 0 on success. */
int           ipc_server_get_peer_cred(ipc_server_t *srv, int client_handle,
    int *pid_out, int *uid_out, int *gid_out);
void          ipc_server_destroy(ipc_server_t *srv);

#endif
