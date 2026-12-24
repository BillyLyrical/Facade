#ifndef FACADED_H
#define FACADED_H

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <sys/types.h>
#include "broker.h"
#include "../com/ipc.h"
#include "../com/ipc_server.h"
#include "../com/sm.h"
#include "../com/transport.h"
#include "../com/wire.h"
#include "../admin/config/config.h"
#include "store/store.h"

/* Surface state (one window, one face, one tree) */
typedef enum {
	SURFACE_INIT,
	SURFACE_WAITING_FACE,
	SURFACE_WAITING_READY,
	SURFACE_RUNNING,
	SURFACE_CLOSING,        /* face sent CLOSE, waiting for app decision */
	SURFACE_REOPEN_PROMPT,  /* app countermanded; viewer shows Because prompt */
	SURFACE_REPLACING,      /* hot-reload / face-swap cutover in flight */
	SURFACE_DEAD
} surface_state_t;

/* Surface state machine events */
enum {
	SURFACE_EV_REGISTER,        /* app sent REGISTER — spawn face, wait HELLO */
	SURFACE_EV_FACE_REUSE,      /* face already running — skip spawn/HELLO */
	SURFACE_EV_FACE_HELLO,      /* face connected */
	SURFACE_EV_FACE_READY,      /* face sent FACE_READY */
	SURFACE_EV_FACE_CLOSE,      /* face sent CMD_CLOSE */
	SURFACE_EV_APP_QUIT,        /* app sent QUIT or disconnected */
	SURFACE_EV_APP_REGISTER,    /* app sent new REGISTER (during CLOSING) */
	SURFACE_EV_TIMEOUT,         /* close/prompt grace expired */
	SURFACE_EV_FACE_DISCONNECT, /* face process died */
	SURFACE_EV_REOPEN_REQUEST,  /* app CMD_REOPEN_REQUEST (Because...) */
	SURFACE_EV_REOPEN_OK,       /* face: user accepted prompt */
	SURFACE_EV_FORCE_CLOSE,     /* face: user Force Close on prompt */
	SURFACE_EV_REPLACE,         /* hot-reload or face-swap starts */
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

	/* Owning session — set on alloc. Handlers use this to reach
	 * the broker (session->m) and the app handle. */
	struct facade_session *session;

	/* FACE info */
	uint32_t        face_idx;       /* index into facaded.faces, or UINT32_MAX */
	int             face_handle;    /* ipc_server client handle on FACE socket */
	char           *face_type;      /* face type for this surface */

	/* Blueprint */
	char           *bp_name;
	char           *bp_text;
	char           *bp_path;

	/* Declared Window[title(...)] captured once at REGISTER from the
	 * blueprint parse. Stable identity for discover listings — runtime
	 * title changes are deliberately not tracked. NULL = none declared. */
	char           *title;

	/* Topology: one window = one surface. When a REGISTER carries N
	 * top-level Window/Dialog children, broker fans out N surfaces and
	 * each keeps only its window for NEW_SURFACE. UINT32_MAX = emit the
	 * whole tree (single-window / no split). */
	uint32_t        window_index;

	/* Stylesheet hot-reload watch (Phase 7): file path + last mtime.
	 * style_path NULL = nothing to watch (global config text or none). */
	char           *style_path;
	time_t          style_mtime;
	uint8_t         style_dialect;

	/* Hot reload / face swap */
	char           *switch_face_type;  /* target face type during swap */
	time_t          close_deadline;    /* CLOSING / REOPEN_PROMPT grace */
	uint8_t         close_reason;      /* REASON_* for CLOSING / SURFACE_CLOSED */
	char           *reopen_text;       /* Because... from app (optional) */
	uint8_t         replace_reason;    /* REASON_HOT_RELOAD | REASON_FACE_SWAP */
	uint32_t        replace_old_face_idx; /* face to destroy at cutover */

	/* Face attach API (option B) — external seat on the FACE socket.
	 * external_handle < 0 = not external. external_pending = TAKE armed,
	 * awaiting FACE_HELLO (no spawn). Disconnect ≠ release: only
	 * FACE_RELEASE restores prev_face_type via normal REPLACE spawn. */
	char           *prev_face_type;     /* release target; NULL if none */
	int             external_handle;    /* FACE client that owns/will own seat */
	uint8_t         external_pending;   /* 1 = armed, waiting for FACE_HELLO */
	time_t          attach_deadline;    /* pending hello timeout; 0 = none */

	/* Multi-viewer OBSERVE (mode 3): read-only FACE handles that get
	 * tree/lifecycle fan-out without the seat. Independent of external_*;
	 * never arms REPLACE. Disconnect drops the handle from this list. */
#define FACADE_SURFACE_MAX_OBSERVERS 8
	int             observer_handles[FACADE_SURFACE_MAX_OBSERVERS];
	uint8_t         observer_count;

	/* Split-seat write-wheel: FACE handle of the delegated writer.
	 * -1 = the seat itself holds the wheel (normal case). WHEEL_TAKE
	 * requires an OBSERVE attach on this surface; WHEEL_RELEASE clears.
	 * Orthogonal to the seat — survives TAKE / FACE_RELEASE. Disconnect
	 * of the holder auto-clears (wheel returns to the seat). */
	int             wheel_handle;

	/* Gated-mirror snapshot (A3): bind sends CMD_BIND_SNAPSHOT then n×FACE_VAR.
	 * Those n go to snap_dest only; afterwards live FACE_VAR fans out to all
	 * observers. snap_dest < 0 = not in a snapshot burst. */
	int             snap_dest;
	uint16_t        snap_left;

	/* N2: raw NEW_SURFACE frame from peer, delivered on local FACE_HELLO */
	uint8_t        *peer_tree;
	uint32_t        peer_tree_len;
};

/* --- Session --- */
typedef struct facade_session facade_session_t;
struct facade_session {
	uint32_t        id;
	int             app_handle;     /* ipc_server client handle */
	char           *app_name;       /* from HELLO */
	char           *app_identity;   /* "name=hash[0:8]" from /proc/pid/exe */
	pid_t           app_pid;        /* from SO_PEERCRED */
	int             is_admin;

	/* Owner daemon (set on session_alloc). Surface handlers reach this. */
	struct facade_broker *m;

	/* Surfaces (windows) owned by this session. Ids are session-local. */
	uint8_t         next_surface_id;
	facade_surface_t *surfaces;
	uint32_t        surface_count;
	uint32_t        surface_cap;

	/* Face this session sticks to across close+REGISTER (blueprint reload).
	 * Seeded on first REGISTER from resolve_app_face/default; updated by
	 * session_switch_face. Without this, toggle reverts to the registry face. */
	char           *face_type;

	/* N2 peer bridge (see peer.h / network.md) */
	int             peer_role;      /* 0=local, 1=app-local+face-remote, 2=app-remote+face-local */
	int             peer_idx;       /* outbound peer index when role=1 */
	int             peer_handle;    /* inbound quic handle when role=2 */
	uint32_t        peer_remote_id; /* peer's session id for wire headers */
	int             proxy_handle;   /* role=2: local face app-channel client (-1 none) */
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

/* --- Broker (daemon state) ---
 * struct facade_broker is the type behind both facaded_t (internal
 * legacy name) and facade_broker_t (public, opaque in broker.h). */
typedef struct facade_broker facaded_t;
struct facade_broker {
	ipc_server_t   *bind_srv;       /* BIND socket server */
	ipc_server_t   *face_srv;       /* FACE socket server */
	char           *face_uri;       /* FACE socket URI for spawn */
	char           *default_face; /* resolved face path for all sessions */

	/* QUIC transport (optional) */
	facade_transport_t *quic_srv;   /* QUIC server transport, NULL if not configured */

	/* N2 peer links (peer.c) — fixed array, FACADE_MAX_PEERS */
	void           *peers;          /* facade_peer_t[] — opaque here to avoid peer.h cycle */
	int             peer_count;
	int             peer_inbound[8]; /* authed quic server handles; -1 free */
	int             peer_proxy_fds[8]; /* role=2 face app-channel clients */
	int             peer_proxy_sess[8]; /* session id per proxy slot */

	facade_store_t *store;
	facade_config_t *config;

	/* Host log-policy lookup (store lives in the host; mechanism must not
	 * reach into it — logging.md §Level). NULL = use the leaf level.
	 * Returns 0-5. facaded fills this; squiz leaves it NULL. */
	int (*log_level_for)(struct facade_broker *m,
	                     const char *app_identity,
	                     const char *face_type);

	/* Policy hooks + grace timings from facade_broker_config_t
	 * (consumed as the carve completes — see broker/plan.md). */
	facade_broker_ops_t ops;
	uint32_t        close_grace_ms;
	uint32_t        prompt_grace_ms;
	uint32_t        face_kill_ms;

	facade_session_t *sessions;
	uint32_t        session_count;
	uint32_t        session_cap;

	facade_face_t  *faces;
	uint32_t        face_count;
	uint32_t        face_cap;

	uint32_t        next_session_id;
	/* Surface ids are session-local (Topology A). No global surface counter. */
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

/* State machine table (lifecycle/surface_sm.c) */
extern const sm_transition_t surface_sm_table[8][SURFACE_EV_COUNT];
extern const char *surface_state_names[];
extern const char *surface_event_names[];

#endif /* FACADED_H */
