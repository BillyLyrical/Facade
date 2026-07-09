#ifndef MASQUED_H
#define MASQUED_H

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <sys/types.h>
#include "../com/ipc.h"
#include "../com/ipc_server.h"
#include "../config/config.h"
#include "../masqued/store/store.h"

/* --- Message types (BIND socket) --- */

/* App → masqued */
#define MSG_HELLO           1
#define MSG_REGISTER        2
#define MSG_BLUEPRINT_TEXT  3
#define MSG_QUIT            4

/* masqued → App */
#define MSG_OK_GET_READY    10
#define MSG_OK_SURFACE      11
#define MSG_ERROR           12
#define MSG_FACE_CRASHED    13

/* Admin → masqued (admin-only, rejected for non-admins) */
#define MSG_CMD_ADD_BLUEPRINT      50
#define MSG_CMD_REMOVE_BLUEPRINT   51
#define MSG_CMD_SAVE_BLUEPRINT     52
#define MSG_CMD_ADD_FACADE         53
#define MSG_CMD_REMOVE_FACADE      54
#define MSG_CMD_SET_DEFAULT_FACADE 55
#define MSG_CMD_SET_PREF           56
#define MSG_CMD_REGISTER_LOGIC     57
#define MSG_CMD_REMOVE_LOGIC       58
#define MSG_CMD_ADD_TRANSLATION    59
#define MSG_CMD_SET_LANGUAGE       60

/* masqued → Admin */
#define MSG_STATE_BLUEPRINTS  70
#define MSG_STATE_FACADES     71
#define MSG_STATE_LOGICS      72
#define MSG_STATE_PREFS       73
#define MSG_CMD_ACK           74
#define MSG_STATE_REFRESH     75

/* --- Message types (FACE socket) --- */

/* FACE → masqued */
#define MSG_FACE_HELLO   20
#define MSG_FACE_READY   21
#define MSG_FACE_SIGNAL  22
#define MSG_FACE_VAR     23
#define MSG_FACE_LOG     24
#define MSG_FACE_DIED    25

/* masqued → FACE */
#define MSG_INIT         30
#define MSG_NEW_SURFACE  31
#define MSG_CLOSE_SURFACE 32
#define MSG_FACE_VAR_SET 33
#define MSG_FACE_SIGNAL_SEND 34

/* --- Flags --- */
#define HELLO_FLAG_ADMIN  0x01

/* --- Session state --- */
typedef enum {
	SESSION_INIT,
	SESSION_WAITING_FACE,
	SESSION_WAITING_READY,
	SESSION_RUNNING,
	SESSION_DEAD
} session_state_t;

/* --- Session --- */
typedef struct masque_session masque_session_t;
struct masque_session {
	uint32_t        id;
	int             app_handle;     /* ipc_server client handle */
	char           *app_name;       /* from HELLO */
	pid_t           app_pid;        /* from SO_PEERCRED */
	int             is_admin;

	/* FACE info */
	uint32_t        face_idx;       /* index into masqued.faces, or UINT32_MAX */
	int             face_handle;    /* ipc_server client handle on FACE socket */
	uint16_t        surface_id;

	/* Blueprint */
	char           *bp_name;
	char           *bp_text;
	char           *bp_path;
	char           *facade_pref;    /* preferred facade from REGISTER */

	session_state_t state;
};

/* --- FACE process --- */
typedef struct masque_face masque_face_t;
struct masque_face {
	char           *face_type;      /* e.g. "veneer" */
	pid_t           face_pid;
	int             face_handle;    /* ipc_server client handle on FACE socket */
	char           *face_uri;       /* FACE's UDS path */
	uint32_t        ref_count;      /* sessions using this FACE */
};

/* --- Masqued (daemon state) --- */
typedef struct masqued masqued_t;
struct masqued {
	ipc_server_t   *bind_srv;       /* BIND socket server */
	ipc_server_t   *face_srv;       /* FACE socket server */

	masque_store_t *store;
	masque_config_t *config;

	masque_session_t *sessions;
	uint32_t        session_count;
	uint32_t        session_cap;

	masque_face_t  *faces;
	uint32_t        face_count;
	uint32_t        face_cap;

	uint32_t        next_session_id;
	uint16_t        next_surface_id;
};

/* --- Core API --- */
masqued_t *masqued_create(const char *bind_uri, const char *face_uri);
int        masqued_start(masqued_t *m);
void       masqued_stop(masqued_t *m);
void       masqued_free(masqued_t *m);

/* Event loop — non-blocking, call from main */
int        masqued_poll(masqued_t *m, int timeout_ms);

/* Get event fd for epoll integration */
int        masqued_bind_fd(const masqued_t *m);
int        masqued_face_fd(const masqued_t *m);

#endif /* MASQUED_H */
