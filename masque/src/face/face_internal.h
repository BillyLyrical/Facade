#ifndef FACE_INTERNAL_H
#define FACE_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include "face.h"
#include "../com/ipc.h"
#include "../com/ipc_client.h"
#include "../com/ipc_server.h"
#include "../com/message.h"
#include "../masqued/parse/opcodes.h"
#include <poll.h>
#include <pthread.h>

#define FACE_MAX_SURFACES 64
#define FACE_MAX_BINDINGS 256
#define FACE_VAR_HASH_SIZE 128
#define FACE_SURFACE_HASH_SIZE 64

struct face_binding {
	char     var_name[64];
	uint32_t node_id;
	int32_t  prop_key;
	uint8_t  val_type;
	int      has_default;
	union { int64_t i; double f; uint8_t b; } default_val;
	char     default_str[64];
};

typedef struct face_surface {
	uint32_t surface_id;
	void    *user_data;
	int      active;

	struct face_binding bindings[FACE_MAX_BINDINGS];
	uint32_t binding_count;
	uint32_t var_hash_head[FACE_VAR_HASH_SIZE];
	uint32_t var_hash_next[FACE_MAX_BINDINGS];

	uint32_t next_node_id;
	struct face_surface *hash_next;
} face_surface_t;

struct masque_face_client {
	ipc_client_t *conn;
	ipc_server_t *app_srv;
	uint32_t      session_id;
	char         *listen_uri;

	/* Thread safety */
	pthread_mutex_t send_lock;
	pthread_mutex_t recv_lock;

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

	face_widget_fn on_widget;   void *widget_ud;
	face_prop_fn   on_prop;     void *prop_ud;
	face_bind_fn   on_bind;     void *bind_ud;
	face_done_fn   on_done;     void *done_ud;
	face_var_fn    on_var;      void *var_ud;
	face_signal_fn on_signal;   void *signal_ud;
	face_log_fn    on_log;      void *log_ud;
	face_config_fn on_config;   void *config_ud;
	face_close_fn  on_close;    void *close_ud;
	void           (*on_close_ack)(uint16_t surface_id, void *ud);
	void           *close_ack_ud;
	face_capture_fn on_capture;    void *capture_ud;

	/* Startup helper — set by on_done during tree parse */
	int tree_received;
};

/* Pack/unpack */
void     pack_u16(uint8_t *buf, uint16_t val);
uint16_t unpack_u16(const uint8_t *buf);

/* Surface hash */
uint32_t        surface_hash_fn(uint32_t id);
face_surface_t *face_surface_lookup(masque_face_conn_t *f, uint32_t surface_id);

/* Var hash */
uint32_t var_hash_fn(const char *name);
void     face_var_hash_insert(face_surface_t *s, uint32_t binding_idx);

/* Tree parser (face_tree.c) */
int face_parse_tree(masque_face_conn_t *f, uint32_t surface_id,
                    const uint8_t *data, uint32_t len);

/* Command channel (face_cmd.c) */
int drain_cmd(masque_face_conn_t *f);

/* Data channel (face_data.c) */
int drain_data(masque_face_conn_t *f);

#endif /* FACE_INTERNAL_H */
