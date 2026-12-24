#ifndef FACE_INTERNAL_H
#define FACE_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include "face.h"
#include "../com/ipc.h"
#include "../com/ipc_client.h"
#include "../com/ipc_server.h"
#include "../com/message.h"
#include "../com/sm.h"
#include "../broker/parse/opcodes.h"
#include <poll.h>
#include <pthread.h>

#define FACE_MAX_SURFACES 64
#define FACE_MAX_BINDINGS 256
#define FACE_VAR_HASH_SIZE 128
#define FACE_SURFACE_HASH_SIZE 64
#define FACE_MAX_BIND_SESSIONS 32

/* --- Face state machine --- */

enum {
	FACE_SM_DEAD,           /* not connected or exited */
	FACE_SM_WAITING,        /* FACE_HELLO sent, waiting for INIT */
	FACE_SM_READY,          /* INIT received, sent FACE_READY */
	FACE_SM_RENDERING,      /* NEW_SURFACE received, tree built */
	FACE_SM_CLOSING,        /* received CMD_CLOSE, waiting for CLOSE_ACK */
	FACE_SM_STATE_COUNT
};

enum {
	FACE_SM_EV_INIT,        /* CMD_INIT from facaded */
	FACE_SM_EV_NEW_SURFACE, /* CMD_NEW_SURFACE from facaded */
	FACE_SM_EV_READY,       /* sent FACE_READY (internal) */
	FACE_SM_EV_CLOSE,       /* CMD_CLOSE from facaded */
	FACE_SM_EV_CLOSE_ACK,   /* CMD_CLOSE_ACK from facaded */
	FACE_SM_EV_CONFIG,      /* CMD_CONFIG from facaded */
	FACE_SM_EV_DISCONNECT,  /* facaded disconnected */
	FACE_SM_EV_COUNT
};

struct face_binding {
	char     var_name[64];
	uint32_t session_id;    /* session that owns this binding */
	uint32_t surface_id;    /* surface whose tree holds the node */
	uint32_t node_id;
	int32_t  prop_key;
	uint8_t  val_type;
	int      has_default;
	union { int64_t i; double f; uint8_t b; } default_val;
	char     default_str[64];
};

/* Var bindings live on the session, not the surface: one var name can
 * fan out to every node in the session (multi-window blueprints bind
 * the same var on several widgets). Surface close only drops that
 * surface's rows; session close drops the whole block. */
#define FACE_VAR_LAST 64

typedef struct {
	char     name[64];
	uint8_t  type;
	uint16_t val_len;
	void    *val;
	int      used;
} face_var_val_t;

typedef struct face_bind_session {
	uint32_t session_id;
	int      active;
	struct face_binding bindings[FACE_MAX_BINDINGS];
	uint32_t binding_count;
	uint32_t var_hash_head[FACE_VAR_HASH_SIZE];
	uint32_t var_hash_next[FACE_MAX_BINDINGS];
	/* Session current values (live only). Defaults never land here —
	 * rebuild/surface-change must repaint live ?? default, and live
	 * has to win. See facade/doc/todo/defaults.md. */
	face_var_val_t last_vals[FACE_VAR_LAST];
	struct face_bind_session *hash_next;
} face_bind_session_t;

/* Per-surface last-value stash. H1: bound vars can land before the face
 * has built widgets (async rebuild). Stash until facade_face_surface_
 * mark_built, then flush via on_var. Default built=1 (no buffering) so
 * sync-build faces keep working; async faces pair mark_unbuilt/mark_built. */
#define FACE_VAR_STASH 64

typedef struct {
	char     name[64];
	uint8_t  type;
	uint16_t val_len;
	void    *val;
	int      used;
} face_var_stash_t;

typedef struct face_surface {
	uint32_t session_id;   /* Topology A: pair key */
	uint32_t surface_id;   /* session-local window index */

	void    *user_data;
	int      active;
	int      built;        /* 0 = stash vars; 1 = deliver immediately */
	face_var_stash_t stash[FACE_VAR_STASH];

	uint32_t next_node_id;
	struct face_surface *hash_next;
} face_surface_t;

/* In-flight inbound message — set just before sm_run() so SM handlers
 * can read cmd/payload without changing sm_handler_t's signature.
 * Valid only for the duration of the handler call. */
struct face_msg {
	uint8_t         cmd;
	uint32_t        session_id;
	uint32_t        surface_id;
	const uint8_t  *payload;
	uint16_t        payload_len;
};

struct facade_face_client {
	ipc_client_t *conn;
	ipc_server_t *app_srv;
	uint32_t      session_id;
	char         *listen_uri;

	/* State machine */
	sm_t          sm;
	struct face_msg current_msg;

	/* Thread safety */
	pthread_mutex_t send_lock;
	pthread_mutex_t recv_lock;
	/* Set while poll/drain owns the recv path; nested entry → ERR_REENTRANT */
	int in_drain;

	/* Connected app handles */
	int           app_handles[64];
	int           app_count;

	uint32_t *cap_widgets;
	uint32_t  cap_widget_count;
	uint32_t *cap_props;
	uint32_t  cap_prop_count;

	/* Style dialect priorities (highest first) */
	uint8_t   style_dialects[STYLE_DIALECT_COUNT];
	uint8_t   style_dialect_count;

	face_surface_t surfaces[FACE_MAX_SURFACES];
	uint32_t surface_count;
	face_surface_t *surface_hash[FACE_SURFACE_HASH_SIZE];

	/* Session-scoped var bindings (see face_bind_session_t) */
	face_bind_session_t bind_sessions[FACE_MAX_BIND_SESSIONS];
	face_bind_session_t *bind_session_hash[FACE_SURFACE_HASH_SIZE];

	face_widget_fn on_widget;   void *widget_ud;
	face_prop_fn   on_prop;     void *prop_ud;
	face_bind_fn   on_bind;     void *bind_ud;
	face_done_fn   on_done;     void *done_ud;
	face_var_fn    on_var;      void *var_ud;
	face_signal_fn on_signal;   void *signal_ud;
	face_log_fn    on_log;      void *log_ud;
	face_config_fn on_config;   void *config_ud;
	face_close_fn  on_close;    void *close_ud;
	void           (*on_close_ack)(uint16_t session_id, uint16_t surface_id, void *ud);
	void           *close_ack_ud;
	face_prompt_reopen_fn on_prompt_reopen; void *prompt_reopen_ud;
	face_hide_fn      on_hide;      void *hide_ud;
	face_capture_fn on_capture;    void *capture_ud;
	face_capture_fn on_capture_text; void *capture_text_ud;

	/* Startup helper — set by on_done during tree parse */
	int tree_received;

	/* Per-surface attach state (multi-surface: one conn serves many
	 * (session, surface) pairs). mode is FACADE_FACE_ATTACH_*.
	 * FACE_READY is swallowed only when the *message's* pair is an
	 * OBSERVE attach — a seat attach (TAKE/GIVEN) or an implicit spawned
	 * seat on another pair proceeds normally. */
#define FACE_MAX_ATTACHES 8
	struct {
		uint32_t session_id;
		uint8_t  surface_id;
		uint8_t  mode;
	} attaches[FACE_MAX_ATTACHES];
	uint8_t attach_count;

	/* Attach API sync reply (query/attach/release wait helpers).
	 * attach_expect_cmd is the cmd we are waiting for; 0 = idle.
	 * attach_reply_cmd is the last attach reply that arrived. */
	uint8_t  attach_expect_cmd;
	uint8_t  attach_reply_cmd;
	uint8_t  attach_reply_status;
	uint8_t  attach_reply_surface;
	uint32_t attach_reply_session;
	facade_face_sessions_t attach_sessions;
};

/* Pack/unpack */
void     pack_u16(uint8_t *buf, uint16_t val);
uint16_t unpack_u16(const uint8_t *buf);

/* Surface hash */
uint32_t        surface_hash_fn(uint32_t session_id, uint32_t surface_id);
face_surface_t *face_surface_lookup(facade_face_conn_t *f, uint32_t session_id, uint32_t surface_id);

/* Session binding hash */
uint32_t            var_hash_fn(const char *name);
face_bind_session_t *face_bind_session_lookup(facade_face_conn_t *f, uint32_t session_id);
face_bind_session_t *face_bind_session_ensure(facade_face_conn_t *f, uint32_t session_id);
void                face_bind_clear_surface(facade_face_conn_t *f, uint32_t session_id, uint32_t surface_id);
void                face_bind_clear_session(facade_face_conn_t *f, uint32_t session_id);
/* Fan out one var value to every binding of that name in the session. */
void                face_bind_dispatch_var(facade_face_conn_t *f, uint32_t session_id,
                                           const char *name, uint8_t val_type,
                                           const void *val, uint16_t val_len);
/* Record a live value (not a default) as the session current value. */
void                face_var_last_put(face_bind_session_t *bs, const char *name,
                                      uint8_t type, const void *val, uint16_t val_len);
face_var_val_t     *face_var_last_find(face_bind_session_t *bs, const char *name);
/* Paint live ?? default onto the face (on_var) and seed defaults into the
 * app value space without firing app on_var. Called at the end of tree
 * parse and from mark_built (rebuild). */
void                face_apply_initial_values(facade_face_conn_t *f,
                                              uint32_t session_id, uint32_t surface_id);
void face_var_stash_put(face_surface_t *s, const char *name, uint8_t type,
                        const void *val, uint16_t val_len);
void face_var_stash_drop(facade_face_conn_t *f, uint32_t session_id,
                         uint32_t surface_id);

/* Capture request dispatch (face.c) — app channel and broker channel */
void face_handle_capture_request(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);
void face_handle_capture_text_request(facade_face_conn_t *f, uint16_t session_id, uint16_t surface_id);

/* Tree parser (face_tree.c) */
int face_parse_tree(facade_face_conn_t *f, uint32_t session_id, uint32_t surface_id,
                    const uint8_t *data, uint32_t len);

/* State machine (state/face_sm.c — handlers ARE the logic) */
extern const sm_transition_t face_sm_table[FACE_SM_STATE_COUNT][FACE_SM_EV_COUNT];
extern const char *face_state_names[FACE_SM_STATE_COUNT];
extern const char *face_event_names[FACE_SM_EV_COUNT];

/* Command channel (face_cmd.c) */
int drain_cmd(facade_face_conn_t *f);

/* Data channel (face_data.c) */
int drain_data(facade_face_conn_t *f);

/* Attach reply parse (face_cmd.c) — fills f->attach_* on 0x28–0x2A */
void face_parse_attach_reply(facade_face_conn_t *f, uint8_t cmd,
                             const uint8_t *payload, uint16_t payload_len);

#endif /* FACE_INTERNAL_H */
