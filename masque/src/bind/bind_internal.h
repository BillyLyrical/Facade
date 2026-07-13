#ifndef BIND_INTERNAL_H
#define BIND_INTERNAL_H

#include "bind.h"
#include "../com/ipc.h"
#include "../com/ipc_client.h"
#include "../com/wire.h"

#define BIND_MAX_SIGNALS 64
#define BIND_MAX_VARS    64
#define BIND_VAR_CACHE   128

typedef struct {
	char name[64];
	masque_signal_fn fn;
	void *ud;
} bind_signal_entry_t;

typedef struct {
	char name[64];
	masque_var_fn fn;
	void *ud;
	int is_catchall;
} bind_var_entry_t;

typedef struct {
	char    name[128];
	uint8_t type;
	uint8_t *val;
	uint16_t val_len;
} var_cache_entry_t;

typedef enum {
	BIND_CONNECTING,
	BIND_WAITING_FACE,
	BIND_WAITING_READY,
	BIND_RUNNING,
	BIND_DEAD
} bind_state_t;

struct masque_bind {
	ipc_client_t *conn;
	ipc_client_t *face_conn;

	uint32_t session_id;
	uint16_t surface_id;
	bind_state_t state;

	bind_signal_entry_t signals[BIND_MAX_SIGNALS];
	int signal_count;

	bind_var_entry_t vars[BIND_MAX_VARS];
	int var_count;

	masque_face_crashed_fn on_face_crashed;
	void *face_crashed_ud;

	masque_disconnected_fn on_disconnected;
	void *disconnected_ud;

	masque_ack_fn on_ack;
	void *ack_ud;

	masque_state_fn on_state;
	void *state_ud;

	var_cache_entry_t var_cache[BIND_VAR_CACHE];
	int var_cache_count;
};

#endif /* BIND_INTERNAL_H */
