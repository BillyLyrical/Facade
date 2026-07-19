#ifndef FACADED_H
#define FACADED_H

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <sys/types.h>
#include "../com/ipc.h"
#include "../com/ipc_server.h"
#include "../com/sm.h"
#include "../com/transport.h"
#include "../com/wire.h"
#include "../config/config.h"
#include "../facaded/store/store.h"

/* Surface state (one window, one face, one tree) */
typedef enum {
	SURFACE_INIT,
	SURFACE_WAITING_FACE,
	SURFACE_WAITING_READY,
	SURFACE_RUNNING,
	SURFACE_CLOSING,    /* face sent CLOSE, waiting for app decision */
	SURFACE_DEAD
} surface_state_t;

/* Surface state machine events */
enum {
	SURFACE_EV_REGISTER,        /* app sent REGISTER */
	SURFACE_EV_FACE_HELLO,      /* face connected */
	SURFACE_EV_FACE_READY,      /* face sent FACE_READY */
	SURFACE_EV_FACE_CLOSE,      /* face sent CMD_CLOSE */
	SURFACE_EV_APP_QUIT,        /* app sent QUIT or disconnected */
	SURFACE_EV_APP_REGISTER,    /* app sent new REGISTER (during CLOSING) */
	SURFACE_EV_TIMEOUT,         /* CLOSING timeout (5s) */
	SURFACE_EV_FACE_DISCONNECT, /* face process died */
	SURFACE_EV_COUNT
};

/* Keep old name for backward compat during refactor */
typedef surface_state_t session_state_t;
#define SESSION_INIT    SURFACE_INIT
#define SESSION_WAITING_FACE   SURFACE_WAITING_FACE
#define SESSION_WAITING_READY  SURFACE_WAITING_READY
#define SESSION_RUNNING  SURFACE_RUNNING
#define SESSION_DEAD     SURFACE_DEAD

/* --- Surface --- */
typedef struct facade_surface facade_surface_t;
struct facade_surface {
	uint32_t        id;             /* surface id (wire protocol key) */

	/* State machine */
	sm_t            sm;

	/* FACE info */
	uint32_t        face_idx;       /* index into facaded.faces, or UINT32_MAX */
	int             face_handle;    /* ipc_server client handle on FACE socket */
	char           *face_type;      /* face type for this surface */

	/* Blueprint */
	char           *bp_name;
	char           *bp_text;
	char           *bp_path;

	/* Hot reload: pending face swap */
	char           *switch_face_type;  /* non-NULL = swap in progress */
	time_t          close_deadline;    /* SURFACE_CLOSING: deadline for app response */
};

#define CROSSAPP_MAX_VARS 32

/* --- Cross-app var declarations --- */
typedef struct {
	char name[64];
} crossapp_var_t;

/* --- Session --- */
typedef struct facade_session facade_session_t;
struct facade_session {
	uint32_t        id;
	int             app_handle;     /* ipc_server client handle */
	char           *app_name;       /* from HELLO */
	char           *app_identity;   /* "name=hash[0:8]" from /proc/pid/exe */
	pid_t           app_pid;        /* from SO_PEERCRED */
	int             is_admin;

	/* Surfaces (windows) owned by this session */
	facade_surface_t *surfaces;
	uint32_t        surface_count;
	uint32_t        surface_cap;

	/* Cross-app: vars this session exposes to other apps */
	crossapp_var_t  exposed[CROSSAPP_MAX_VARS];
	uint32_t        exposed_count;

	/* Cross-app: vars this session accepts from other apps */
	crossapp_var_t  accepted[CROSSAPP_MAX_VARS];
	uint32_t        accepted_count;
};

/* --- FACE process --- */
typedef struct facade_face facade_face_t;
struct facade_face {
	char           *face_type;      /* e.g. "veneer" */
	pid_t           face_pid;
	int             face_handle;    /* ipc_server client handle on FACE socket */
	char           *face_uri;       /* FACE's UDS path */
	uint32_t        ref_count;      /* sessions using this FACE */
	uint8_t         style_dialects[4]; /* preferred style dialects, highest first */
	uint8_t         style_dialect_count;
	time_t          kill_deadline;  /* non-blocking face kill: 0 = no pending kill */
};

/* --- Facaded (daemon state) --- */
typedef struct facaded facaded_t;
struct facaded {
	ipc_server_t   *bind_srv;       /* BIND socket server */
	ipc_server_t   *face_srv;       /* FACE socket server */
	char           *face_uri;       /* FACE socket URI for spawn */
	char           *default_face; /* resolved face path for all sessions */

	/* QUIC transport (optional) */
	facade_transport_t *quic_srv;   /* QUIC server transport, NULL if not configured */

	facade_store_t *store;
	facade_config_t *config;

	facade_session_t *sessions;
	uint32_t        session_count;
	uint32_t        session_cap;

	facade_face_t  *faces;
	uint32_t        face_count;
	uint32_t        face_cap;

	uint32_t        next_session_id;
	uint16_t        next_surface_id;
};

/* --- Core API --- */
facaded_t *facaded_create(const char *bind_uri, const char *face_uri);
int        facaded_start(facaded_t *m);
void       facaded_stop(facaded_t *m);
void       facaded_free(facaded_t *m);

/* Event loop — non-blocking, call from main */
int        facaded_poll(facaded_t *m, int timeout_ms);

/* Get event fd for epoll integration */
int        facaded_bind_fd(const facaded_t *m);
int        facaded_face_fd(const facaded_t *m);

/* State machine table (session.c) */
extern const sm_transition_t surface_sm_table[6][SURFACE_EV_COUNT];
extern const char *surface_state_names[];
extern const char *surface_event_names[];

#endif /* FACADED_H */
