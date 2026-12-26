#ifndef BIND_INTERNAL_H
#define BIND_INTERNAL_H

#include "bind.h"
#include "../com/ipc.h"
#include "../com/ipc_client.h"
#include "../com/wire.h"
#include "../com/sm.h"
#include "../broker/parse/opcodes.h"
#include <pthread.h>

/* Was 64; groucho (~83) and facade-acme (~80) overflowed silently.
 * 512 is a deliberate over-size — see facade/doc/todo/next.md open question. */
#define BIND_MAX_SIGNALS 512
#define BIND_MAX_VARS    64
#define BIND_VAR_CACHE   128
#define BIND_MAX_SURFACES 16

/* --- Bind state machine --- */

enum {
	BIND_SM_DEAD,           /* not connected */
	BIND_SM_WAITING_HELLO,  /* connected, HELLO sent */
	BIND_SM_WAITING_READY,  /* OK_HELLO received */
	BIND_SM_RUNNING,        /* OK_SURFACE received, connected to face */
	BIND_SM_CRASHED,        /* FACE_CRASHED received */
	BIND_SM_STATE_COUNT
};

enum {
	BIND_SM_EV_OK_HELLO,    /* CMD_OK_HELLO from facaded */
	BIND_SM_EV_OK_SURFACE,  /* CMD_OK_SURFACE from facaded */
	BIND_SM_EV_FACE_CRASHED,/* CMD_FACE_CRASHED from facaded */
	BIND_SM_EV_LAST_SURFACE,/* CMD_LAST_SURFACE from facaded */
	BIND_SM_EV_DISCONNECT,  /* facaded disconnected */
	BIND_SM_EV_COUNT
};

typedef struct {
	char name[64];
	facade_signal_fn fn;
	void *ud;
} bind_signal_entry_t;

typedef struct {
	char name[64];
	facade_var_fn fn;
	void *ud;
	int is_catchall;
} bind_var_entry_t;

typedef struct {
	char    name[128];
	uint8_t type;
	uint8_t origin;   /* 0=unset, 1=default, 2=live. Live never demotes. */
	uint8_t *val;
	uint16_t val_len;
} var_cache_entry_t;

#define BIND_ORIGIN_UNSET   0
#define BIND_ORIGIN_DEFAULT 1
#define BIND_ORIGIN_LIVE    2

/* --- Per-surface state --- */
typedef struct {
	uint16_t session_id;   /* Topology A pair with surface_id */
	uint16_t surface_id;
	ipc_client_t *face_conn;
	var_cache_entry_t var_cache[BIND_VAR_CACHE];
	int var_cache_count;
	/* Gated-mirror (A1): 1 = broker has observers on this surface, so
	 * live vars/signals are also copied to the bind socket. */
	uint8_t observer_mirror;
} bind_surface_t;

/* In-flight inbound message — set just before sm_run() so SM handlers
 * can read cmd/payload without changing sm_handler_t's signature.
 * Valid only for the duration of the handler call.
 * Session id is the wire header value (mis-route probe in on_ok_surface). */
struct bind_msg {
	uint8_t         cmd;
	uint16_t        session_id;
	uint16_t        surface_id;
	const uint8_t  *payload;
	uint16_t        payload_len;
};

struct facade_bind {
	ipc_client_t *conn;

	uint32_t session_id;

	/* State machine */
	sm_t          sm;
	struct bind_msg current_msg;

	/* Thread safety — separate send/recv locks (recv_lock → send_lock order) */
	pthread_mutex_t send_lock;
	pthread_mutex_t recv_lock;
	/* Set while poll/drain owns the recv path; nested entry → ERR_REENTRANT */
	int in_drain;

	/* Signals and vars (global, shared across surfaces) */
	bind_signal_entry_t signals[BIND_MAX_SIGNALS];
	int signal_count;

	bind_var_entry_t vars[BIND_MAX_VARS];
	int var_count;

	/* Callbacks */
	facade_face_crashed_fn on_face_crashed;
	void *face_crashed_ud;

	facade_disconnected_fn on_disconnected;
	void *disconnected_ud;

	facade_ack_fn on_ack;
	void *ack_ud;

	facade_state_fn on_state;
	void *state_ud;

	facade_surface_closed_fn on_surface_closed;
	void *surface_closed_ud;

	facade_surface_ready_fn on_surface_ready;
	void *surface_ready_ud;

	facade_capture_fn on_capture;
	void *capture_ud;
	facade_capture_text_fn on_capture_text;
	void *capture_text_ud;

	/* Multi-surface tracking */
	bind_surface_t surfaces[BIND_MAX_SURFACES];
	int surface_count;
	int active_surface_idx;  /* index into surfaces[], -1 = none */

	/* Reload guard — suppresses face_crashed and last_surface during reload */
	int reloading;
};

/* --- Pack/unpack (bind.c) --- */
void     bind_pack_u16(uint8_t *buf, uint16_t val);
void     bind_pack_u32(uint8_t *buf, uint32_t val);
uint16_t bind_unpack_u16(const uint8_t *buf);
uint32_t bind_unpack_u32(const uint8_t *buf);
void     bind_pack_i16(uint8_t *buf, int16_t val);
void     bind_pack_i32(uint8_t *buf, int32_t val);
int16_t  bind_unpack_i16(const uint8_t *buf);
int32_t  bind_unpack_i32(const uint8_t *buf);
size_t   bind_value_size(uint8_t type, const void *val);
void     bind_pack_value(uint8_t *buf, uint8_t type, const void *val);

/* --- Message builder (bind.c) --- */
uint8_t *bind_build_msg(uint8_t cmd, uint16_t session, uint8_t surface,
                        const void *extra, uint32_t extra_len,
                        uint32_t *out_len);
int      bind_append_str(uint8_t **buf, uint32_t *len, const char *s);
int      bind_append_u8(uint8_t **buf, uint32_t *len, uint8_t val);
int      bind_append_value(uint8_t **buf, uint32_t *len,
                           uint8_t type, const void *val);

/* --- Send (bind.c) --- */
int      bind_send_to_surface(facade_bind_t *b, uint16_t surface_id,
                               uint8_t cmd, const char *name,
                               uint8_t val_type, const void *val);

/* --- Var cache (bind.c) — per-surface --- */
void     bind_var_cache_update(bind_surface_t *s, const char *name,
                               uint8_t type, const void *val);
void     bind_var_cache_set_default(bind_surface_t *s, const char *name,
                                    uint8_t type, const void *val);
void     bind_var_cache_free(bind_surface_t *s);
void     bind_var_cache_replay(bind_surface_t *s);
/* Gated-mirror late-join (A3): push cache to broker for one observer. */
void     bind_var_cache_snapshot(facade_bind_t *b, bind_surface_t *s,
                                 uint16_t dest_handle);
/* Copy one incoming face-originated var/signal to the broker for observers. */
void     bind_mirror_raw(facade_bind_t *b, bind_surface_t *s,
                         uint8_t cmd, const uint8_t *payload, uint16_t len);

/* --- Surface helpers (bind.c) --- */
bind_surface_t *bind_surface_find(facade_bind_t *b, uint16_t surface_id);
bind_surface_t *bind_surface_add(facade_bind_t *b, uint16_t surface_id,
                                 ipc_client_t *face_conn);
void            bind_surface_remove(facade_bind_t *b, uint16_t surface_id);

/* --- Recv dispatch (bind_recv.c) --- */
int      bind_recv_one(facade_bind_t *b, ipc_client_t *src);

/* State machine table (state/bind_sm.c) */
extern const sm_transition_t bind_sm_table[BIND_SM_STATE_COUNT][BIND_SM_EV_COUNT];
extern const char *bind_state_names[BIND_SM_STATE_COUNT];
extern const char *bind_event_names[BIND_SM_EV_COUNT];

#endif /* BIND_INTERNAL_H */
